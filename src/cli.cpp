#include "cli.h"

#include "core/backup.h"
#include "core/drive.h"
#include "core/pen.h"
#include "core/videolink.h"

#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QProcess>
#include <QTimer>

#include <csignal>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace {

const char *const kHelp = R"(Usage: bookii [--pen FOLDER] COMMAND

Without a command, the window opens.

  status                      the pen's state
  list                        the titles on the pen
  search TEXT                 search the online catalogue
  sync                        download titles you tapped, and updates
  add NUMBER...               download titles by number
  remove NUMBER...            remove titles from the pen
  mp3 list|add|get|remove     your own music on the pen
  rec list|add|get|remove     recordings made with the pen
  backup                      copy everything on the pen to this computer
  backups                     the backups made so far
  restore [BACKUP]            put a backup back, the newest if none is named
  firmware [--install]        compare firmware versions, or update
                              (makes a backup first)
  report                      send the pen's usage log to its maker
  video                       play videos from books over Bluetooth
  eject                       detach the pen safely

Options:
  --pen FOLDER   where the pen is mounted (normally found by itself)
  -y, --yes      do not ask (sync, remove, restore, firmware, report)
  --replace      overwrite files (mp3 and rec: add, get)
  --to FOLDER    where to copy files to (mp3 and rec: get; backup)
  --firmware     put the old firmware back, too (restore)
  --no-way-back  update even if the old firmware is not to be had (firmware)
  --version      this program's version
)";

volatile std::sig_atomic_t s_interrupted = 0;

bool interrupted() { return s_interrupted != 0; }

// Ctrl+C ends long work in an orderly way, without half a file on the pen
class InterruptGuard
{
public:
    InterruptGuard()
    {
        s_interrupted = 0;
        m_old = std::signal(SIGINT, [](int) {
            if (s_interrupted)
                ::_exit(130);
            s_interrupted = 1;
        });
    }
    ~InterruptGuard() { std::signal(SIGINT, m_old); }

private:
    void (*m_old)(int);
};

struct Options
{
    QString pen;
    QString to;
    bool yes = false;
    bool replace = false;
    bool install = false;
    bool firmware = false;
    bool noWayBack = false;
    QStringList words; // the command and what it is about
};

class Cli
{
public:
    Cli(QTextStream &out, QTextStream &err) : out(out), err(err) {}

    void run(const QStringList &arguments)
    {
        parse(arguments);
        const QString command = o.words.takeFirst();
        if (command == u"search")
            return search();
        if (command == u"video")
            return video();
        if (command == u"backups")
            return backups();
        using Function = void (Cli::*)(Pen &);
        const QMap<QString, Function> commands{
            {u"status"_s, &Cli::status}, {u"list"_s, &Cli::list},     {u"sync"_s, &Cli::sync},
            {u"add"_s, &Cli::add},       {u"remove"_s, &Cli::remove}, {u"mp3"_s, &Cli::music},
            {u"rec"_s, &Cli::recordings}, {u"firmware"_s, &Cli::firmware}, {u"report"_s, &Cli::report},
            {u"backup"_s, &Cli::backup}, {u"restore"_s, &Cli::restore}, {u"eject"_s, &Cli::eject},
        };
        const Function function = commands.value(command);
        if (!function)
            throw BookiiError(u"There is no command \"%1\". See: bookii --help"_s.arg(command));
        if (!o.pen.isEmpty() && !Pen::looksLikeOne(o.pen))
            throw BookiiError(u"%1 does not look like a BOOKii pen."_s.arg(o.pen));
        const QString root = o.pen.isEmpty() ? Drive::find() : o.pen;
        if (root.isEmpty())
            throw BookiiError(u"No BOOKii pen found. Is it plugged in?"_s);
        Pen pen(root);
        (this->*function)(pen);
    }

private:
    void parse(const QStringList &arguments)
    {
        bool onlyWords = false;
        for (qsizetype i = 0; i < arguments.size(); ++i) {
            const QString &word = arguments[i];
            const auto value = [&] {
                if (i + 1 >= arguments.size())
                    throw BookiiError(u"%1 needs a folder."_s.arg(word));
                return arguments[++i];
            };
            if (onlyWords || !word.startsWith(u'-'))
                o.words.append(word);
            else if (word == u"--")
                onlyWords = true;
            else if (word == u"--pen")
                o.pen = value();
            else if (word == u"--to")
                o.to = value();
            else if (word == u"-y" || word == u"--yes")
                o.yes = true;
            else if (word == u"--replace")
                o.replace = true;
            else if (word == u"--install")
                o.install = true;
            else if (word == u"--firmware")
                o.firmware = true;
            else if (word == u"--no-way-back")
                o.noWayBack = true;
            else
                throw BookiiError(u"There is no option \"%1\". See: bookii --help"_s.arg(word));
        }
        if (o.words.isEmpty())
            throw BookiiError(u"No command given. See: bookii --help"_s);
    }

    bool confirm(const QString &question)
    {
        if (o.yes)
            return true;
        if (!::isatty(STDIN_FILENO))
            throw BookiiError(u"Add --yes to go ahead without being asked."_s);
        out << question << " [y/N] " << Qt::flush;
        const QString answer = QTextStream(stdin).readLine().trimmed().toLower();
        return QStringList{u"y"_s, u"yes"_s, u"j"_s, u"ja"_s}.contains(answer);
    }

    Progress progress(const QString &label)
    {
        if (!::isatty(STDERR_FILENO))
            return {};
        auto clock = std::make_shared<QElapsedTimer>();
        return [this, clock, label](qint64 done, qint64 total) {
            if (clock->isValid() && clock->elapsed() < 200 && done != total)
                return;
            clock->start();
            const QString share = total > 0 ? u"%1%"_s.arg(100 * done / total, 3) : u"    "_s;
            err << u"\r  %1  %2  %3"_s.arg(share).arg(humanSize(done), 9).arg(label.left(50), -50)
                << (done == total ? "\n" : "") << Qt::flush;
        };
    }

    QList<int> numbers() const
    {
        QList<int> mids;
        for (const QString &word : o.words) {
            bool ok = false;
            const int mid = word.toInt(&ok);
            if (!ok || mid < 1 || mid > 99999)
                throw BookiiError(u"\"%1\" is not a title number."_s.arg(word));
            if (!mids.contains(mid))
                mids.append(mid);
        }
        if (mids.isEmpty())
            throw BookiiError(u"Which title? Give its number."_s);
        return mids;
    }

    void printTitles(const QList<Title> &titles, bool onPen)
    {
        for (const Title &title : titles) {
            out << titleNumber(title.mid) << "  v"
                << u"%1 "_s.arg(title.version ? QString::number(*title.version) : u"?"_s, -4);
            if (onPen)
                out << u"%1  "_s.arg(humanSize(title.size), 9);
            out << title.label();
            if (!title.publisher.isEmpty())
                out << "  (" << title.publisher << ')';
            if (onPen && !title.hasAudio)
                out << "  [audio missing]";
            out << '\n';
        }
    }

    void installAll(Pen &pen, const QList<Job> &jobs)
    {
        const InterruptGuard guard;
        int failed = 0;
        for (qsizetype i = 0; i < jobs.size(); ++i) {
            const Title &title = jobs[i].title;
            out << u"[%1/%2] %3 (%4)\n"_s.arg(i + 1).arg(jobs.size()).arg(title.label(), jobs[i].reason) << Qt::flush;
            try {
                pen.install(title, progress(title.label()), interrupted);
            } catch (const DiskError &) {
                throw;
            } catch (const Cancelled &) {
                throw;
            } catch (const BookiiError &error) {
                ++failed;
                err << "  failed: " << error.text() << '\n' << Qt::flush;
            }
        }
        if (failed > 0)
            throw BookiiError(u"%1 of %2 titles could not be installed."_s.arg(failed).arg(jobs.size()));
        out << "Done. Run 'bookii eject' before unplugging the pen.\n";
    }

    static QString orUnknown(const std::optional<int> &version)
    {
        return version ? QString::number(*version) : u"unknown"_s;
    }

    // --- commands

    void status(Pen &pen)
    {
        const SystemVersions versions = pen.systemVersions();
        const Pen::Space space = pen.space();
        QStringList pending;
        for (const int mid : pen.pending())
            pending.append(titleNumber(mid));
        out << "Pen:         " << pen.root() << '\n'
            << "Space:       " << humanSize(space.free) << " free of " << humanSize(space.total) << '\n'
            << "Firmware:    " << orUnknown(versions.firmware) << "   Image: " << orUnknown(versions.image) << '\n';
        if (const auto waiting = pen.waitingFirmware())
            out << "Update:      version " << *waiting << " is ready; the pen installs it when switched on\n";
        out << "Titles:      " << pen.titles().size() << '\n'
            << "Pending:     " << (pending.isEmpty() ? u"none"_s : pending.join(u", "_s)) << '\n'
            << "Music files: " << pen.audio(pen.musicFolder()).size() << '\n'
            << "Recordings:  " << pen.audio(pen.recordingsFolder()).size() << '\n';
    }

    void list(Pen &pen) { printTitles(pen.titles(), true); }

    void search()
    {
        const InterruptGuard guard;
        QList<Title> hits;
        for (const Title &title : Server::fetchCatalogue(interrupted)) {
            if (titleMatches(title, o.words.join(u' ')))
                hits.append(title);
        }
        sortByLabel(hits);
        printTitles(hits, false);
        if (hits.isEmpty())
            err << "Nothing found.\n";
    }

    void sync(Pen &pen)
    {
        const SyncPlan plan = planSync(pen);
        for (const int mid : plan.unknown)
            err << "Title " << titleNumber(mid) << " is waiting on the pen, but the server does not know it.\n";
        err.flush();
        if (plan.jobs.isEmpty()) {
            out << "Everything is up to date.\n";
            return;
        }
        for (const Job &job : plan.jobs)
            out << titleNumber(job.title.mid) << "  " << job.title.label() << "  (" << job.reason << ")\n";
        if (confirm(u"Download %1 title(s)?"_s.arg(plan.jobs.size())))
            installAll(pen, plan.jobs);
    }

    void add(Pen &pen)
    {
        const QList<int> mids = numbers();
        const TitleMap found = Server::fetchTitles(mids);
        QStringList missing;
        QList<Job> jobs;
        for (const int mid : mids) {
            if (const auto title = found.constFind(mid); title != found.constEnd())
                jobs.append({*title, u"version %1"_s.arg(title->version.value_or(1))});
            else
                missing.append(titleNumber(mid));
        }
        if (!missing.isEmpty())
            throw BookiiError(u"The server does not know: %1"_s.arg(missing.join(u", "_s)));
        installAll(pen, jobs);
    }

    void remove(Pen &pen)
    {
        QMap<int, QString> names;
        for (const Title &title : pen.titles())
            names.insert(title.mid, title.label());
        for (const int mid : numbers()) {
            if (!confirm(u"Remove %1 from the pen?"_s.arg(names.value(mid, u"title "_s + titleNumber(mid)))))
                continue;
            pen.remove(mid);
            out << "Removed " << titleNumber(mid) << ".\n";
        }
    }

    void music(Pen &pen) { audio(pen, pen.musicFolder()); }
    void recordings(Pen &pen) { audio(pen, pen.recordingsFolder()); }

    void audio(Pen &pen, const QString &folder)
    {
        const InterruptGuard guard;
        const QString action = o.words.isEmpty() ? u"list"_s : o.words.takeFirst();
        if (action == u"list") {
            for (const QFileInfo &file : pen.audio(folder))
                out << u"%1  "_s.arg(humanSize(file.size()), 9) << file.fileName() << '\n';
        } else if (action == u"add") {
            needWords();
            for (const QString &source : std::as_const(o.words)) {
                const QString target = pen.addAudio(folder, source, o.replace, progress(QFileInfo(source).fileName()),
                                                    interrupted);
                out << "Copied " << QFileInfo(target).fileName() << " to the pen.\n";
            }
        } else if (action == u"get") {
            QStringList names = o.words;
            if (names.isEmpty()) {
                for (const QFileInfo &file : pen.audio(folder))
                    names.append(file.fileName());
            }
            const QString to = o.to.isEmpty() ? u"."_s : o.to;
            if (!QDir().mkpath(to))
                throw BookiiError(u"Could not make the folder %1."_s.arg(to));
            for (const QString &name : std::as_const(names)) {
                const QString source = pen.findAudio(folder, name);
                const QString target = QDir(to).filePath(QFileInfo(source).fileName());
                if (QFileInfo::exists(target) && !o.replace)
                    throw BookiiError(u"%1 exists already. Use --replace to overwrite it."_s.arg(target));
                copyFile(source, target, progress(name), interrupted);
                out << "Saved " << target << '\n';
            }
        } else if (action == u"remove") {
            needWords();
            for (const QString &name : std::as_const(o.words)) {
                const QString path = pen.findAudio(folder, name);
                if (confirm(u"Delete %1 from the pen?"_s.arg(QFileInfo(path).fileName()))) {
                    removeFile(path);
                    out << "Deleted " << QFileInfo(path).fileName() << ".\n";
                }
            }
        } else {
            throw BookiiError(u"\"%1\" is none of list, add, get and remove."_s.arg(action));
        }
    }

    void needWords() const
    {
        if (o.words.isEmpty())
            throw BookiiError(u"Which files?"_s);
    }

    void firmware(Pen &pen)
    {
        const SystemVersions have = pen.systemVersions(), newest = Server::fetchSystemVersions();
        out << "Firmware: " << orUnknown(have.firmware) << " on the pen, newest is " << *newest.firmware << '\n'
            << "Image:    " << orUnknown(have.image) << " on the pen, newest is " << *newest.image << '\n';
        if (!o.install) {
            out << "Run 'bookii firmware --install' to update the pen.\n";
            return;
        }
        if (pen.outdated(newest) == SystemVersions()) {
            out << "The pen has the newest firmware already.\n";
            return;
        }
        out << "A few pens have been reported dead after a firmware update, and no backup revives a pen\n"
               "that does not start any more. Is the battery full?\n";
        if (!confirm(u"Put the update on the pen?"_s))
            return;
        const InterruptGuard guard;
        const Backup saved = makeBackup(pen);
        if (!saved.hasFirmware() && !o.noWayBack)
            throw BookiiError(u"Stopped before the update: without the old firmware there is no way back to it. "
                               "Add --no-way-back to update all the same."_s);
        pen.stageFirmware(newest, steps(), interrupted);
        out << "The update is on the pen, but not installed yet.\n" << updateSteps() << '\n';
    }

    StepProgress steps()
    {
        return [this](const QString &name) { return progress(name); };
    }

    Backup makeBackup(const Pen &pen)
    {
        const Backup saved = Backup::make(pen, o.to.isEmpty() ? Backup::defaultParent() : o.to, steps(), interrupted);
        out << "Backup:   " << saved.fileCount() << " files, " << humanSize(saved.size()) << ", in " << saved.folder() << '\n';
        if (saved.hasFirmware())
            out << "          with the maker's file of firmware " << orUnknown(saved.versions().firmware) << '\n';
        else
            out << "          without the firmware: " << saved.firmwareProblem() << '\n';
        out.flush();
        return saved;
    }

    void backup(Pen &pen)
    {
        const InterruptGuard guard;
        makeBackup(pen);
    }

    void backups()
    {
        const QList<Backup> all = Backup::all(o.to.isEmpty() ? Backup::defaultParent() : o.to);
        for (const Backup &one : all) {
            out << QFileInfo(one.folder()).fileName() << u"  %1 files  %2  firmware "_s.arg(one.fileCount(), 4).arg(humanSize(one.size()), 9)
                << orUnknown(one.versions().firmware) << (one.hasFirmware() ? "" : " (its file is missing)") << '\n';
        }
        if (all.isEmpty())
            err << "There are no backups yet.\n";
    }

    Backup chosenBackup() const
    {
        const QString parent = o.to.isEmpty() ? Backup::defaultParent() : o.to;
        if (!o.words.isEmpty()) {
            const QString name = o.words.join(u' '); // the names have a blank in them
            const QString inParent = QDir(parent).filePath(name);
            return Backup(QFileInfo(inParent).isDir() ? inParent : name);
        }
        const QList<Backup> all = Backup::all(parent);
        if (all.isEmpty())
            throw BookiiError(u"There are no backups yet."_s);
        return all.first();
    }

    void restore(Pen &pen)
    {
        const Backup chosen = chosenBackup();
        out << "Backup " << QFileInfo(chosen.folder()).fileName() << ", firmware " << orUnknown(chosen.versions().firmware) << '\n'
            << "Files that are missing on the pen or differ are put back. Newer ones stay.\n";
        if (o.firmware)
            out << "It is not known whether the pen installs an older firmware, and it can fail like any update.\n";
        if (!confirm(u"Put this backup on the pen?"_s))
            return;
        const InterruptGuard guard;
        out << "Files put back: " << chosen.restore(pen, steps(), interrupted) << '\n' << Qt::flush;
        if (o.firmware) {
            chosen.stageFirmware(pen, steps(), interrupted);
            out << "The old firmware is on the pen, but not installed yet.\n" << updateSteps() << '\n';
        }
    }

    void report(Pen &pen)
    {
        const QList<Pen::Use> uses = pen.usageSummary();
        if (uses.isEmpty()) {
            out << "The pen's usage log is empty.\n";
            return;
        }
        for (const Pen::Use &use : uses)
            out << u"%1 x "_s.arg(use.count, 5) << use.title << '\n';
        if (confirm(u"Send these title numbers to the maker of the pen and empty the log?"_s)) {
            pen.sendUsage();
            out << "Sent.\n";
        }
    }

    void video()
    {
        const InterruptGuard guard;
        out << "Stop with Ctrl+C.\n" << Qt::flush;
        QEventLoop loop;
        VideoLink link;
        bool gaveUp = false;
        QObject::connect(&link, &VideoLink::stateChanged, &loop, [this](const QString &text) {
            out << text << '\n' << Qt::flush;
        });
        QObject::connect(&link, &VideoLink::videoFound, &loop, [this](const QUrl &url) {
            out << "Video: " << url.toString() << '\n' << Qt::flush;
            QProcess::startDetached(u"xdg-open"_s, {QString::fromLatin1(url.toEncoded())});
        });
        QObject::connect(&link, &VideoLink::ended, &loop, [&] {
            gaveUp = true;
            loop.quit();
        });
        QTimer poll;
        QObject::connect(&poll, &QTimer::timeout, &loop, [&loop] {
            if (interrupted())
                loop.quit();
        });
        poll.start(100);
        QTimer::singleShot(0, &link, &VideoLink::start);
        loop.exec();
        if (gaveUp)
            throw BookiiError(u"No connection to the pen."_s);
        throw Cancelled();
    }

    void eject(Pen &pen)
    {
        Drive::eject(pen.root());
        out << "You can unplug the pen now.\n";
    }

    QTextStream &out;
    QTextStream &err;
    Options o;
};

} // namespace

int runCli(const QStringList &arguments, QTextStream &out, QTextStream &err)
{
    if (arguments.contains(u"--help"_s) || arguments.contains(u"-h"_s)) {
        out << kHelp << Qt::flush;
        return 0;
    }
    if (arguments.contains(u"--version"_s)) {
        out << "bookii " << PROJECT_VERSION_STRING << '\n' << Qt::flush;
        return 0;
    }
    int code = 0;
    try {
        Cli(out, err).run(arguments);
    } catch (const Cancelled &) {
        err << "\nStopped.\n";
        code = 130;
    } catch (const BookiiError &error) {
        out.flush();
        err << "bookii: " << error.text() << '\n';
        code = 1;
    }
    out.flush();
    err.flush();
    return code;
}
