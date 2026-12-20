#include "penmanager.h"

#include "core/backup.h"
#include "core/drive.h"
#include "core/videolink.h"

#include <QDir>

using namespace Qt::StringLiterals;

namespace {

QString s_fixedRoot;

QString findRoot(bool mount)
{
    if (!s_fixedRoot.isEmpty())
        return Pen::looksLikeOne(s_fixedRoot) ? s_fixedRoot : QString();
    return mount ? Drive::find() : Drive::findMounted();
}

QVariantMap titleRow(const Title &title)
{
    return {
        {u"id"_s, title.mid},
        {u"number"_s, titleNumber(title.mid)},
        {u"name"_s, title.label()},
        {u"publisher"_s, title.publisher},
        {u"author"_s, title.author},
        {u"isbn"_s, title.isbn},
        {u"kind"_s, title.kind},
        {u"version"_s, title.version.value_or(0)},
        {u"size"_s, title.size},
        {u"sizeText"_s, title.size > 0 ? humanSize(title.size) : QString()},
        {u"hasAudio"_s, title.hasAudio},
        {u"cover"_s, QUrl()},
        {u"onPen"_s, 0},
        {u"search"_s, searchText(title)},
    };
}

QList<QVariantMap> audioRows(const QFileInfoList &files)
{
    QList<QVariantMap> rows;
    for (const QFileInfo &file : files) {
        rows.append({{u"id"_s, file.fileName()},
                     {u"name"_s, file.fileName()},
                     {u"size"_s, file.size()},
                     {u"sizeText"_s, humanSize(file.size())},
                     {u"changed"_s, file.lastModified().toSecsSinceEpoch()},
                     {u"changedText"_s, QLocale().toString(file.lastModified().date(), QLocale::ShortFormat)},
                     {u"url"_s, QUrl::fromLocalFile(file.filePath())},
                     {u"search"_s, file.fileName().toLower()}});
    }
    return rows;
}

const QStringList kTitleRoles{u"id"_s,      u"number"_s, u"name"_s,     u"publisher"_s, u"version"_s,
                              u"size"_s,    u"sizeText"_s, u"hasAudio"_s, u"onPen"_s};
const QStringList kAudioRoles{u"id"_s, u"name"_s, u"sizeText"_s, u"changedText"_s, u"url"_s};

} // namespace

PenManager::PenManager(QObject *parent)
    : QObject(parent)
    , m_titles(kTitleRoles, u"name"_s)
    , m_music(kAudioRoles, u"name"_s)
    , m_recordings(kAudioRoles, u"name"_s)
    , m_catalogue(kTitleRoles, u"name"_s)
{
    m_thread.setMaxThreadCount(1);
    // Notices the pen being plugged in or pulled out
    m_watch.setInterval(3000);
    connect(&m_watch, &QTimer::timeout, this, [this] { scan(false, false); });
    m_watch.start();
    scan(true, true);
}

PenManager::~PenManager()
{
    m_cancel = true;
    m_thread.waitForDone();
}

void PenManager::setFixedRoot(const QString &root) { s_fixedRoot = root; }

// --- background work --------------------------------------------------------

void PenManager::work(const QString &step, const Task &task)
{
    if (m_busy)
        return;
    m_busy = true;
    m_cancel = false;
    m_step = step;
    m_done = 0;
    m_total = -1;
    emit busyChanged();
    emit progressChanged();
    m_thread.start([this, task] {
        Finish finish;
        try {
            finish = task();
        } catch (const Cancelled &) {
        } catch (const BookiiError &error) {
            finish = [this, text = error.text()] { emit failed(tr("That did not work"), text); };
        } catch (const std::exception &error) { // never leave the window stuck on "busy"
            finish = [this, text = QString::fromLocal8Bit(error.what())] {
                emit failed(tr("That did not work"), text);
            };
        }
        QMetaObject::invokeMethod(this, [this, finish] {
            m_busy = false;
            emit busyChanged();
            // The lists first, then what the window says about it
            scan(false, true, finish);
        });
    });
}

StepProgress PenManager::steps()
{
    return [this](const QString &name) -> Progress {
        QMetaObject::invokeMethod(this, [this, name] {
            m_step = name;
            m_done = 0;
            m_total = -1;
            emit progressChanged();
        });
        auto clock = std::make_shared<QElapsedTimer>();
        return [this, clock](qint64 done, qint64 total) {
            if (clock->isValid() && clock->elapsed() < 80 && done != total)
                return;
            clock->start();
            QMetaObject::invokeMethod(this, [this, done, total] {
                m_done = done;
                m_total = total;
                emit progressChanged();
            });
        };
    };
}

CancelCheck PenManager::cancelled() const
{
    return [this] { return m_cancel.load(); };
}

double PenManager::progress() const { return m_total > 0 ? std::min(1.0, double(m_done) / double(m_total)) : -1; }

QString PenManager::progressText() const
{
    return m_total > 0 ? tr("%1 of %2").arg(humanSize(m_done), humanSize(m_total))
                       : m_done > 0 ? humanSize(m_done) : QString();
}

// --- reading the pen --------------------------------------------------------

PenManager::State PenManager::readState(bool mount)
{
    State state;
    state.root = findRoot(mount);
    if (state.root.isEmpty())
        return state;
    const Pen pen(state.root);
    state.space = pen.space();
    state.firmware = pen.systemVersions().firmware.value_or(0);
    state.waitingFirmware = pen.waitingFirmware().value_or(0);
    state.pending = int(pen.pending().size());
    for (const Title &title : pen.titles()) {
        QVariantMap row = titleRow(title);
        if (const QString cover = pen.coverFile(title.mid); !cover.isEmpty())
            row.insert(u"cover"_s, QUrl::fromLocalFile(cover));
        row.insert(u"onPen"_s, title.version.value_or(0));
        state.titles.append(row);
    }
    state.music = audioRows(pen.audio(pen.musicFolder()));
    state.recordings = audioRows(pen.audio(pen.recordingsFolder()));
    state.found = true;
    return state;
}

// Reads the pen again if it is another one than before, or if forced to
void PenManager::scan(bool mount, bool force, const Finish &then)
{
    if (m_busy || (m_scanning && !force))
        return;
    m_scanning = true;
    m_thread.start([this, mount, force, then, known = m_state.root] {
        std::optional<State> state;
        QString problem;
        try {
            if (force || findRoot(false) != known)
                state = readState(mount);
        } catch (const BookiiError &error) {
            state = State();
            problem = error.text();
        }
        QMetaObject::invokeMethod(this, [this, state, problem, then] {
            m_scanning = false;
            if (state)
                setState(*state);
            if (!problem.isEmpty())
                emit failed(tr("Could not read the pen"), problem);
            if (then)
                then();
        });
    });
}

void PenManager::setState(const State &state)
{
    m_state = state;
    m_titles.setRows(state.titles);
    m_music.setRows(state.music);
    m_recordings.setRows(state.recordings);
    markInstalled();
    emit penChanged();
}

// Which of the catalogue's titles are on the pen, and in which version
void PenManager::markInstalled()
{
    if (m_known.isEmpty())
        return;
    QMap<int, int> onPen;
    for (const QVariantMap &row : std::as_const(m_state.titles))
        onPen.insert(row.value(u"id"_s).toInt(), row.value(u"hasAudio"_s).toBool() ? row.value(u"version"_s).toInt() : 0);
    QList<QVariantMap> rows;
    rows.reserve(m_known.size());
    for (const Title &title : std::as_const(m_known)) {
        QVariantMap row = titleRow(title);
        row.insert(u"onPen"_s, onPen.value(title.mid));
        row.insert(u"cover"_s, title.publisherId ? Server::coverUrl(title) : QUrl());
        rows.append(row);
    }
    m_catalogue.setRows(rows);
}

double PenManager::used() const
{
    return m_state.space.total > 0 ? 1 - double(m_state.space.free) / double(m_state.space.total) : 0;
}

QString PenManager::spaceText() const
{
    return tr("%1 free of %2").arg(humanSize(m_state.space.free), humanSize(m_state.space.total));
}

void PenManager::refresh() { scan(true, true); }

void PenManager::eject()
{
    work(tr("Ejecting…"), [this, root = m_state.root]() -> Finish {
        Drive::eject(root);
        return [this] { emit ejected(); };
    });
}

// --- titles -----------------------------------------------------------------

void PenManager::planSync()
{
    work(tr("Asking the BOOKii server…"), [this, root = m_state.root]() -> Finish {
        const SyncPlan plan = ::planSync(Pen(root), cancelled());
        return [this, plan] {
            QStringList jobs, unknown;
            m_planned.clear();
            for (const Job &job : plan.jobs) {
                jobs.append(u"%1 (%2)"_s.arg(job.title.label(), job.reason));
                m_planned.append(job.title);
            }
            for (const int mid : plan.unknown)
                unknown.append(titleNumber(mid));
            emit syncPlanned(jobs, unknown.isEmpty() ? QString()
                                                     : tr("Not known to the server: %1").arg(unknown.join(u", "_s)));
        };
    });
}

void PenManager::startSync() { install(m_planned); }

void PenManager::loadCatalogue()
{
    work(tr("Loading the catalogue…"), [this]() -> Finish {
        const TitleMap all = Server::fetchCatalogue(cancelled());
        return [this, all] {
            m_known = all;
            markInstalled();
        };
    });
}

void PenManager::installSelected()
{
    QList<Title> titles;
    for (const QVariant &id : m_catalogue.selected()) {
        if (const auto title = m_known.constFind(id.toInt()); title != m_known.constEnd())
            titles.append(*title);
    }
    install(titles);
}

void PenManager::install(const QList<Title> &titles)
{
    if (titles.isEmpty() || !connected())
        return;
    work(tr("Downloading…"), [this, titles, root = m_state.root]() -> Finish {
        Pen pen(root);
        const StepProgress progress = steps();
        QStringList problems;
        int number = 0;
        for (const Title &title : titles) {
            ++number;
            const QString name = titles.size() > 1 ? tr("%1 (%2 of %3)").arg(title.label()).arg(number).arg(titles.size())
                                                   : title.label();
            try {
                pen.install(title, progress(name), cancelled());
            } catch (const DiskError &) {
                throw;
            } catch (const Cancelled &) {
                throw;
            } catch (const BookiiError &error) {
                problems.append(title.label() + u": "_s + error.text());
            }
        }
        return [this, problems, count = titles.size()] {
            if (problems.isEmpty())
                emit finished(count == 1 ? tr("The title is on the pen") : tr("%1 titles are on the pen").arg(count));
            else
                emit failed(tr("Some titles could not be installed"), problems.join(u'\n'));
        };
    });
}

void PenManager::removeSelected()
{
    QList<int> mids;
    for (const QVariant &id : m_titles.selected())
        mids.append(id.toInt());
    if (mids.isEmpty())
        return;
    work(tr("Removing…"), [this, mids, root = m_state.root]() -> Finish {
        Pen pen(root);
        for (const int mid : mids)
            pen.remove(mid);
        return [this, count = mids.size()] {
            emit finished(count == 1 ? tr("Title removed") : tr("%1 titles removed").arg(count));
        };
    });
}

// --- own audio --------------------------------------------------------------

QString PenManager::folderPath(const QString &folder) const
{
    const Pen pen(m_state.root);
    return folder == u"music" ? pen.musicFolder() : pen.recordingsFolder();
}

QStringList PenManager::alreadyOnPen(const QString &folder, const QList<QUrl> &files) const
{
    QStringList names;
    for (const QVariantMap &row : folder == u"music" ? m_state.music : m_state.recordings)
        names.append(row.value(u"name"_s).toString());
    QStringList twice;
    for (const QUrl &file : files) {
        if (names.contains(safeName(file.fileName()), Qt::CaseInsensitive))
            twice.append(file.fileName());
    }
    return twice;
}

void PenManager::addAudio(const QString &folder, const QList<QUrl> &files)
{
    if (files.isEmpty() || !connected())
        return;
    work(tr("Copying…"), [this, files, target = folderPath(folder), root = m_state.root]() -> Finish {
        Pen pen(root);
        const StepProgress progress = steps();
        for (const QUrl &file : files)
            pen.addAudio(target, file.toLocalFile(), true, progress(file.fileName()), cancelled());
        return [this, count = files.size()] {
            emit finished(count == 1 ? tr("The file is on the pen") : tr("%1 files are on the pen").arg(count));
        };
    });
}

QStringList PenManager::alreadyIn(const QUrl &target, const QStringList &names) const
{
    const QDir folder(target.toLocalFile());
    QStringList twice;
    for (const QString &name : names) {
        if (folder.exists(name))
            twice.append(name);
    }
    return twice;
}

void PenManager::saveAudio(const QString &folder, const QStringList &names, const QUrl &target)
{
    if (names.isEmpty() || !target.isLocalFile())
        return;
    work(tr("Copying…"), [this, names, target, from = folderPath(folder), root = m_state.root]() -> Finish {
        const Pen pen(root);
        const StepProgress progress = steps();
        const QDir to(target.toLocalFile());
        for (const QString &name : names)
            copyFile(pen.findAudio(from, name), to.filePath(name), progress(name), cancelled());
        return [this, to, count = names.size()] {
            emit finished(count == 1 ? tr("Saved in %1").arg(to.path()) : tr("%1 files saved in %2").arg(count).arg(to.path()));
        };
    });
}

void PenManager::deleteAudio(const QString &folder, const QStringList &names)
{
    if (names.isEmpty())
        return;
    work(tr("Deleting…"), [this, names, from = folderPath(folder), root = m_state.root]() -> Finish {
        const Pen pen(root);
        for (const QString &name : names)
            removeFile(pen.findAudio(from, name));
        return [this, count = names.size()] {
            emit finished(count == 1 ? tr("File deleted") : tr("%1 files deleted").arg(count));
        };
    });
}

// --- firmware and usage log -------------------------------------------------

void PenManager::checkFirmware()
{
    work(tr("Asking the BOOKii server…"), [this, root = m_state.root]() -> Finish {
        const SystemVersions newest = Server::fetchSystemVersions(cancelled());
        const Pen pen(root);
        const bool outdated = pen.outdated(newest) != SystemVersions();
        const auto have = pen.systemVersions().firmware;
        return [this, newest, outdated, have] {
            m_newest = newest;
            emit firmwareChecked(outdated, have ? QString::number(*have) : tr("unknown"),
                                 QString::number(*newest.firmware));
        };
    });
}

void PenManager::startFirmware(bool anyway)
{
    if (!m_newest.firmware)
        return;
    work(tr("Backing up the pen…"), [this, anyway, newest = m_newest, root = m_state.root]() -> Finish {
        Pen pen(root);
        if (!anyway) { // else the backup was made just before
            const Backup saved = Backup::make(pen, Backup::defaultParent(), steps(), cancelled());
            if (!saved.hasFirmware())
                return [this, reason = saved.firmwareProblem()] { emit noWayBack(reason); };
        }
        pen.stageFirmware(newest, steps(), cancelled());
        return [this] { emit firmwareStaged(updateSteps()); };
    });
}

void PenManager::makeBackup()
{
    work(tr("Backing up the pen…"), [this, root = m_state.root]() -> Finish {
        const Backup saved = Backup::make(Pen(root), Backup::defaultParent(), steps(), cancelled());
        return [this, saved] { emit backupMade(saved.folder(), saved.firmwareProblem()); };
    });
}

QVariantList PenManager::backups() const
{
    QVariantList rows;
    for (const Backup &backup : Backup::all(Backup::defaultParent())) {
        rows.append(QVariantMap{
            {u"folder"_s, backup.folder()},
            {u"label"_s, tr("%1, firmware %2, %3").arg(QLocale().toString(backup.made(), QLocale::ShortFormat),
                                                       backup.versions().firmware ? QString::number(*backup.versions().firmware)
                                                                                  : tr("unknown"),
                                                       humanSize(backup.size()))},
            {u"firmware"_s, backup.versions().firmware.value_or(0)},
            {u"hasFirmware"_s, backup.hasFirmware()},
        });
    }
    return rows;
}

void PenManager::restoreBackup(const QString &folder, bool firmware)
{
    work(tr("Reading the backup…"), [this, folder, firmware, root = m_state.root]() -> Finish {
        Pen pen(root);
        const Backup backup(folder);
        const int count = backup.restore(pen, steps(), cancelled());
        if (firmware) {
            backup.stageFirmware(pen, steps(), cancelled());
            return [this] { emit firmwareStaged(updateSteps()); };
        }
        return [this, count] {
            emit finished(count == 0 ? tr("The pen has everything from the backup already")
                                     : count == 1 ? tr("1 file put back") : tr("%1 files put back").arg(count));
        };
    });
}

void PenManager::readUsage()
{
    work(tr("Reading the usage log…"), [this, root = m_state.root]() -> Finish {
        QStringList uses;
        for (const Pen::Use &use : Pen(root).usageSummary())
            uses.append(u"%1 × %2"_s.arg(use.count).arg(use.title));
        return [this, uses] { emit usageRead(uses); };
    });
}

void PenManager::sendUsage()
{
    work(tr("Sending…"), [this, root = m_state.root]() -> Finish {
        Pen(root).sendUsage();
        return [this] { emit finished(tr("The usage report was sent")); };
    });
}

// --- videos -----------------------------------------------------------------

void PenManager::connectVideos()
{
    if (m_link)
        return;
    m_link = new VideoLink(QDBusConnection::systemBus(), this);
    connect(m_link, &VideoLink::stateChanged, this, [this](const QString &text) {
        m_videoState = text;
        emit videosChanged();
    });
    connect(m_link, &VideoLink::videoFound, this, [this](const QUrl &url) {
        m_videos.removeAll(url.toString());
        m_videos.prepend(url.toString());
        emit videosChanged();
        emit videoFound(url);
    });
    connect(m_link, &VideoLink::ended, this, [this] {
        m_link->deleteLater();
        m_link = nullptr;
        emit videosChanged();
    });
    emit videosChanged();
    m_link->start();
}

void PenManager::disconnectVideos()
{
    if (!m_link)
        return;
    m_link->stop();
    m_link->deleteLater();
    m_link = nullptr;
    m_videoState.clear();
    emit videosChanged();
}
