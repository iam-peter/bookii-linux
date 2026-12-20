#include "pen.h"

#include <QDir>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryDir>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

QStringList linesOf(const QString &text)
{
    static const QRegularExpression breaks(u"\r\n|\r|\n"_s);
    return text.split(breaks, Qt::SkipEmptyParts);
}

// The lines with their ends
QList<QByteArray> recordsOf(const QByteArray &data)
{
    QList<QByteArray> records;
    qsizetype start = 0;
    while (start < data.size()) {
        const qsizetype end = data.indexOf('\n', start);
        const qsizetype next = end < 0 ? data.size() : end + 1;
        records.append(data.sliced(start, next - start));
        start = next;
    }
    return records;
}

Title titleFromInfo(int mid, const QString &text)
{
    QMap<QString, QString> info;
    for (const QString &line : linesOf(text)) {
        if (const qsizetype colon = line.indexOf(u':'); colon >= 0)
            info.insert(line.first(colon).trimmed().toLower(), line.sliced(colon + 1).trimmed());
    }
    Title title;
    title.mid = mid;
    title.name = info.value(u"name"_s);
    title.publisher = info.value(u"publisher"_s);
    title.author = info.value(u"author"_s);
    title.isbn = info.value(u"isbn"_s);
    title.kind = info.value(u"type"_s);
    if (const QString area = info.value(u"book area code"_s); !area.isEmpty())
        title.area = area;
    bool ok = false;
    if (const int version = info.value(u"book version"_s).toInt(&ok); ok)
        title.version = version;
    return title;
}

// The same fields, order and line ends as in the files on a real pen
QByteArray infoOf(const Title &title)
{
    const QList<std::pair<QString, QString>> fields{
        {u"Name"_s, title.name},
        {u"Publisher"_s, title.publisher},
        {u"Author"_s, title.author},
        {u"Book Version"_s, QString::number(title.version.value_or(1))},
        {u"URL"_s, title.coverUrl},
        {u"ThumbMD5"_s, {}},
        {u"FileMD5"_s, {}},
        {u"Book Area Code"_s, title.area},
        {u"Type"_s, title.kind},
        {u"ISBN"_s, title.isbn},
        {u"Volume"_s, QString::number(title.volume)},
    };
    QString text;
    for (const auto &[name, value] : fields)
        text += name + u": "_s + value + u"\r\n"_s;
    return text.toUtf8();
}

} // namespace

Pen::Pen(const QString &root)
    : m_root(QDir::cleanPath(root))
    , m_book(childPath(m_root, u"book"_s))
    , m_configure(childPath(m_root, u"configure"_s))
    , m_music(childPath(m_root, u"mp3"_s))
    , m_recordings(childPath(m_root, u"diyrecord"_s))
{
}

bool Pen::looksLikeOne(const QString &root)
{
    if (root.isEmpty() || !QFileInfo(root).isDir())
        return false;
    const QString configure = childPath(root, u"configure"_s);
    return QFileInfo(childPath(configure, u"settings.ini"_s)).isFile()
           || (QFileInfo(childPath(root, u"book"_s)).isDir() && QFileInfo(configure).isDir());
}

Pen::Space Pen::space() const
{
    const QStorageInfo storage(m_root);
    return {storage.bytesAvailable(), storage.bytesTotal()};
}

void Pen::needSpace(qint64 size) const
{
    const qint64 free = space().free;
    if (size > free)
        throw BookiiError(u"Not enough room on the pen: %1 needed, %2 free."_s.arg(humanSize(size), humanSize(free)));
}

// --- firmware ---------------------------------------------------------------

SystemVersions Pen::systemVersions() const
{
    SystemVersions versions;
    for (const QString &line : linesOf(readText(childPath(m_configure, u"settings.ini"_s)))) {
        const QString key = line.section(u'=', 0, 0).trimmed().toLower();
        if (key == u"firmwareversion")
            versions.firmware = firstNumber(line.section(u'=', 1));
        else if (key == u"imageversion")
            versions.image = firstNumber(line.section(u'=', 1));
    }
    return versions;
}

SystemVersions Pen::outdated(const SystemVersions &newest) const
{
    const SystemVersions have = systemVersions();
    SystemVersions result;
    if (newest.firmware && have.firmware.value_or(0) < *newest.firmware)
        result.firmware = newest.firmware;
    if (newest.image && have.image.value_or(0) < *newest.image)
        result.image = newest.image;
    return result;
}

QFileInfoList Pen::updateFiles(const QString &ending) const
{
    QFileInfoList files = QDir(m_configure).entryInfoList(QDir::Files | QDir::Hidden);
    files.removeIf([&ending](const QFileInfo &file) { return file.suffix().compare(ending, Qt::CaseInsensitive) != 0; });
    return files;
}

std::optional<int> Pen::waitingFirmware() const
{
    static const QRegularExpression name(u"^firmwareV(\\d+)\\.bin$"_s, QRegularExpression::CaseInsensitiveOption);
    const int have = systemVersions().firmware.value_or(0);
    std::optional<int> waiting;
    for (const QFileInfo &file : updateFiles(u"bin"_s)) {
        const int version = name.match(file.fileName()).captured(1).toInt();
        if (version != have && version > waiting.value_or(0))
            waiting = version;
    }
    return waiting;
}

void Pen::stageFirmware(const SystemVersions &newest, const StepProgress &progress, const CancelCheck &cancelled)
{
    const QTemporaryDir folder;
    if (!folder.isValid())
        throw DiskError(folder.errorString());
    QStringList files;
    const auto fetch = [&](const QString &name, void (*check)(const QString &)) {
        const QString path = folder.filePath(name);
        Server::download(Server::softwareUrl(name), path, progress ? progress(u"Downloading "_s + name) : Progress(),
                         cancelled);
        check(path);
        files.append(path);
    };
    const SystemVersions wanted = outdated(newest);
    if (wanted.firmware)
        fetch(u"firmwareV%1.bin"_s.arg(*wanted.firmware), Server::checkFirmware);
    if (wanted.image)
        fetch(u"imageisoV%1.iso"_s.arg(*wanted.image), Server::checkImage);
    putUpdates(files, progress, cancelled);
}

void Pen::stageFirmwareFile(const QString &path, const StepProgress &progress, const CancelCheck &cancelled)
{
    const int version = firstNumber(QFileInfo(path).fileName()).value_or(0);
    if (version == systemVersions().firmware)
        throw BookiiError(u"The pen has firmware %1 already."_s.arg(version));
    Server::checkFirmware(path);
    putUpdates({path}, progress, cancelled);
}

void Pen::putUpdates(const QStringList &files, const StepProgress &progress, const CancelCheck &cancelled)
{
    const auto targetOf = [this](const QString &file) { return m_configure + u'/' + QFileInfo(file).fileName(); };
    qint64 size = 0;
    for (const QString &file : files)
        size += QFileInfo(file).size();
    needSpace(size);
    try {
        for (const QString &file : files) {
            const QString name = QFileInfo(file).fileName();
            for (const QFileInfo &old : updateFiles(QFileInfo(file).suffix()))
                removeFile(old.filePath());
            copyFile(file, targetOf(file), progress ? progress(u"Copying "_s + name) : Progress(), cancelled);
            if (!sameContent(file, targetOf(file)))
                throw BookiiError(u"%1 did not arrive intact on the pen. It was removed again."_s.arg(name));
        }
    } catch (...) {
        for (const QString &file : files) // never leave half an update behind
            QFile::remove(targetOf(file));
        throw;
    }
}

// --- usage log --------------------------------------------------------------

QStringList Pen::usage() const
{
    QStringList numbers;
    for (const QString &line : linesOf(readText(childPath(m_configure, u"log.txt"_s)))) {
        const QString number = line.section(u'=', 1).remove(QChar(0)).trimmed();
        if (!number.isEmpty())
            numbers.append(number);
    }
    return numbers;
}

QList<Pen::Use> Pen::usageSummary() const
{
    QMap<int, QString> names;
    for (const Title &title : titles())
        names.insert(title.mid, title.label());
    const QStringList numbers = usage();
    QStringList different = numbers;
    different.removeDuplicates();
    QList<Use> uses;
    for (const QString &number : std::as_const(different))
        uses.append({names.value(firstNumber(number).value_or(0), u"Title "_s + number), int(numbers.count(number))});
    std::stable_sort(uses.begin(), uses.end(), [](const Use &a, const Use &b) { return a.count > b.count; });
    return uses;
}

void Pen::sendUsage()
{
    const QStringList numbers = usage();
    if (numbers.isEmpty())
        return;
    Server::sendReport(numbers);
    replaceBytes(childPath(m_configure, u"log.txt"_s), {});
}

// --- titles -----------------------------------------------------------------

QMap<int, Pen::TitleFiles> Pen::titleFiles() const
{
    static const QRegularExpression pattern(u"^(\\d{1,5})_[a-z]{2}\\.(kii|txt|png)$"_s,
                                            QRegularExpression::CaseInsensitiveOption);
    QMap<int, TitleFiles> files;
    const QFileInfoList entries = QDir(m_book).entryInfoList(QDir::Files | QDir::Hidden);
    for (const QFileInfo &entry : entries) {
        if (const auto match = pattern.match(entry.fileName()); match.hasMatch())
            files[match.captured(1).toInt()].insert(match.captured(2).toLower(), entry.filePath());
    }
    return files;
}

QList<Title> Pen::titles() const
{
    QList<Title> result;
    const auto all = titleFiles();
    for (auto it = all.begin(); it != all.end(); ++it) {
        const TitleFiles &files = it.value();
        Title title = titleFromInfo(it.key(), files.contains(u"txt"_s) ? readText(files[u"txt"_s]) : QString());
        title.hasAudio = files.contains(u"kii"_s);
        for (const QString &path : files)
            title.size += QFileInfo(path).size();
        result.append(title);
    }
    sortByLabel(result);
    return result;
}

QString Pen::coverFile(int mid) const { return titleFiles().value(mid).value(u"png"_s); }

QList<int> Pen::pending() const
{
    QList<int> mids;
    for (const QString &line : linesOf(readText(childPath(m_configure, u"tbd.txt"_s)))) {
        const int mid = firstNumber(line).value_or(0);
        if (mid > 0 && !mids.contains(mid))
            mids.append(mid);
    }
    return mids;
}

// The pen writes fixed 16-byte records ("MID=862", zero bytes, CR LF) and
// fills the file up with zero bytes. What remains must keep that form.
void Pen::dropPending(int mid)
{
    const QString path = childPath(m_configure, u"tbd.txt"_s);
    const QByteArray old = readBytes(path);
    QByteArray kept;
    bool dropped = false;
    for (const QByteArray &record : recordsOf(old)) {
        if (QByteArray(record).replace('\0', "").trimmed().isEmpty())
            continue;
        if (firstNumber(QString::fromLatin1(record)).value_or(0) == mid)
            dropped = true;
        else
            kept += record;
    }
    if (!dropped)
        return;
    if (!kept.isEmpty() && old.endsWith('\0'))
        kept = kept.leftJustified(old.size(), '\0');
    replaceBytes(path, kept);
}

void Pen::install(const Title &title, const Progress &progress, const CancelCheck &cancelled)
{
    if (!title.publisherId || !title.version)
        throw BookiiError(u"The server has no download for %1."_s.arg(title.label()));
    if (!QDir().mkpath(m_book))
        throw DiskError(u"Could not make the folder for titles on the pen."_s);
    const QString stem = m_book + u'/' + titleNumber(title.mid) + u"_en"_s;
    const TitleFiles old = titleFiles().value(title.mid);

    {
        const PartFile part(stem + u".kii"_s);
        Server::download(Server::audioUrl(title), part.path, progress, cancelled,
                         [this](qint64 size) { needSpace(size); });
        Server::checkAudio(part.path);
        renameFile(part.path, old.value(u"kii"_s, stem + u".kii"_s));
    }
    try {
        const PartFile part(stem + u".png"_s);
        Server::download(Server::coverUrl(title), part.path, {}, cancelled);
        renameFile(part.path, old.value(u"png"_s, stem + u".png"_s));
    } catch (const DiskError &) {
        throw;
    } catch (const Cancelled &) {
        throw;
    } catch (const BookiiError &) {
        // Not every title has a cover, and the pen does not need it
    }
    // Written last: it states the version, so it must not be there too early
    replaceBytes(old.value(u"txt"_s, stem + u".txt"_s), infoOf(title));
    dropPending(title.mid);
}

void Pen::remove(int mid)
{
    const TitleFiles files = titleFiles().value(mid);
    if (files.isEmpty() && !pending().contains(mid))
        throw BookiiError(u"Title %1 is not on the pen."_s.arg(titleNumber(mid)));
    for (const QString &path : files)
        removeFile(path);
    dropPending(mid);
}

// --- own audio --------------------------------------------------------------

bool Pen::isAudio(const QString &fileName)
{
    return fileName.endsWith(u".mp3"_s, Qt::CaseInsensitive) || fileName.endsWith(u".wav"_s, Qt::CaseInsensitive);
}

QFileInfoList Pen::audio(const QString &folder) const
{
    QFileInfoList files = QDir(folder).entryInfoList(QDir::Files | QDir::Hidden, QDir::Name | QDir::IgnoreCase);
    files.removeIf([](const QFileInfo &file) {
        return !isAudio(file.fileName()) || file.fileName().startsWith(u"._"_s);
    });
    return files;
}

QString Pen::findAudio(const QString &folder, const QString &name) const
{
    for (const QFileInfo &file : audio(folder)) {
        if (file.fileName().compare(name, Qt::CaseInsensitive) == 0)
            return file.filePath();
    }
    throw BookiiError(u"There is no %1 in the pen's %2 folder."_s.arg(name, QFileInfo(folder).fileName()));
}

QString Pen::addAudio(const QString &folder, const QString &source, bool replace, const Progress &progress,
                      const CancelCheck &cancelled)
{
    const QFileInfo file(source);
    if (!file.isFile())
        throw BookiiError(u"%1 is not a file."_s.arg(source));
    if (!isAudio(file.fileName()))
        throw BookiiError(u"%1: the pen plays only MP3 and WAV files."_s.arg(file.fileName()));
    if (!QDir().mkpath(folder))
        throw DiskError(u"Could not make the folder %1 on the pen."_s.arg(QFileInfo(folder).fileName()));
    const QString target = childPath(folder, safeName(file.fileName()));
    if (QFileInfo::exists(target)
        && (!replace || QFileInfo(target).canonicalFilePath() == file.canonicalFilePath()))
        throw BookiiError(u"%1 is already on the pen."_s.arg(QFileInfo(target).fileName()));
    needSpace(file.size());
    copyFile(source, target, progress, cancelled);
    return target;
}

// --- sync -------------------------------------------------------------------

SyncPlan planSync(const Pen &pen, const CancelCheck &cancelled)
{
    TitleMap local;
    for (const Title &title : pen.titles())
        local.insert(title.mid, title);
    const QList<int> pending = pen.pending();
    const TitleMap remote = Server::fetchTitles(local.keys() + pending, cancelled);

    SyncPlan plan;
    for (const Title &title : remote) {
        const auto have = local.constFind(title.mid);
        if (have == local.constEnd() || !have->hasAudio)
            plan.jobs.append({title, u"new"_s});
        else if (!have->version)
            plan.jobs.append({title, u"unknown version on the pen"_s});
        else if (*title.version > *have->version)
            plan.jobs.append({title, u"update %1 → %2"_s.arg(*have->version).arg(*title.version)});
        else if (pending.contains(title.mid))
            plan.jobs.append({title, u"requested again by the pen"_s});
    }
    for (const int mid : pending) {
        if (!remote.contains(mid))
            plan.unknown.append(mid);
    }
    std::sort(plan.unknown.begin(), plan.unknown.end());
    return plan;
}

QString updateSteps()
{
    return u"1. Eject the pen and unplug it.\n"
           "2. Make sure its battery is full, then switch it on.\n"
           "3. It updates itself for about six to ten minutes and then switches off. "
           "Do not switch it off or plug it in during that time."_s;
}
