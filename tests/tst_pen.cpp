#include "cli.h"
#include "core/backup.h"
#include "core/drive.h"
#include "fakeserver.h"

#include <QTest>

using namespace Qt::StringLiterals;

namespace {

class FullPen : public Pen
{
public:
    using Pen::Pen;
    Space space() const override { return {1000, 2000}; }
};

struct Result
{
    int code;
    QString out;
    QString err;
};

template<typename Function>
QString errorOf(const Function &function)
{
    try {
        function();
    } catch (const BookiiError &error) {
        return error.text();
    }
    return {};
}

} // namespace

// The core and the command line, with a simulated pen and server
class TestPen : public QObject
{
    Q_OBJECT

    std::unique_ptr<FakeServer> server;
    std::unique_ptr<FakePen> files;

    Result run(const QStringList &arguments) const
    {
        Result result;
        QTextStream out(&result.out), err(&result.err);
        result.code = runCli(QStringList{u"--pen"_s, files->root()} + arguments, out, err);
        return result;
    }
    Pen pen() const { return Pen(files->root()); }

private slots:
    void init()
    {
        server = std::make_unique<FakeServer>();
        files = std::make_unique<FakePen>();
        Backup::setDefaultParent(files->outside(u"backups"_s));
    }

    void detectsPen()
    {
        QVERIFY(Pen::looksLikeOne(files->root()));
        QVERIFY(!Pen::looksLikeOne(files->path(u"book"_s)));
        QVERIFY(!Pen::looksLikeOne({}));
        QCOMPARE(pen().systemVersions().firmware, 90);
        QCOMPARE(pen().systemVersions().image, 92);
    }

    void syncInstallsPending()
    {
        QCOMPARE(pen().pending(), QList<int>({8, 9662}));
        const Result result = run({u"sync"_s, u"--yes"_s});
        QCOMPARE(result.err, QString());
        QCOMPARE(result.code, 0);
        QCOMPARE(files->names(u"book"_s), QStringList({u"00008_en.kii"_s, u"00008_en.png"_s, u"00008_en.txt"_s,
                                                       u"09662_en.kii"_s, u"09662_en.txt"_s}));
        QCOMPARE(files->read(u"book/00008_en.kii"_s), audioFile(8));
        QCOMPARE(QString::fromUtf8(files->read(u"book/00008_en.txt"_s)),
                 u"Name: Buch 8\r\nPublisher: Müller & Söhne\r\nAuthor: A: B C\r\n"
                  "Book Version: 6\r\nURL:  <img> \r\nThumbMD5: \r\nFileMD5: \r\n"
                  "Book Area Code: en\r\nType: Buch\r\nISBN: 978-3\r\nVolume: 1\r\n"_s);
        QCOMPARE(files->read(u"configure/tbd.txt"_s), QByteArray());
        const Title title = pen().titles().first();
        QCOMPARE(title.mid, 8);
        QCOMPARE(title.version, 6);
        QCOMPARE(title.author, u"A: B C"_s);
        QVERIFY(title.hasAudio);
        QVERIFY(run({u"sync"_s}).out.contains(u"up to date"_s));
    }

    void syncUpdatesOldVersion()
    {
        run({u"sync"_s, u"--yes"_s});
        server->medias[8].version = 7;
        server->files[u"2/8/7/00008_en.kii"_s] = audioFile(8, 500'000);
        const SyncPlan plan = planSync(pen());
        QCOMPARE(plan.jobs.size(), 1);
        QCOMPARE(plan.jobs[0].reason, u"update 6 → 7"_s);
        run({u"sync"_s, u"--yes"_s});
        QVERIFY(planSync(pen()).jobs.isEmpty());
        QCOMPARE(files->read(u"book/00008_en.kii"_s).size(), 500'000);
    }

    void failureKeepsTitlePending()
    {
        server->files.remove(u"2/8/6/00008_en.kii"_s);
        const Result result = run({u"sync"_s, u"--yes"_s});
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(u"404"_s));
        QCOMPARE(pen().pending(), QList<int>({8}));
        QCOMPARE(files->read(u"configure/tbd.txt"_s), records({8}));
        QCOMPARE(files->names(u"book"_s), QStringList({u"09662_en.kii"_s, u"09662_en.txt"_s}));
    }

    void unknownTitleStays()
    {
        files->write(u"configure/tbd.txt"_s, records({12345}));
        QVERIFY(run({u"sync"_s, u"--yes"_s}).err.contains(u"12345"_s));
        QCOMPARE(files->read(u"configure/tbd.txt"_s), records({12345}));
    }

    void resumesBrokenDownload()
    {
        server->drops[u"2/8/6/00008_en.kii"_s] = 3;
        QCOMPARE(run({u"add"_s, u"8"_s}).code, 0);
        QCOMPARE(files->read(u"book/00008_en.kii"_s), audioFile(8));
    }

    void givesUpWithoutLeftovers()
    {
        server->drops[u"2/8/6/00008_en.kii"_s] = 99;
        QCOMPARE(run({u"add"_s, u"8"_s}).code, 1);
        QCOMPARE(files->names(u"book"_s), QStringList());
    }

    void badFileDoesNotReplaceGoodOne()
    {
        run({u"add"_s, u"8"_s});
        server->medias[8].version = 7;
        for (const QByteArray &bad : {QByteArray(), QByteArray("<html>oops</html>").repeated(10), QByteArray(5000, '\0')}) {
            server->files[u"2/8/7/00008_en.kii"_s] = bad;
            QCOMPARE(run({u"add"_s, u"8"_s}).code, 1);
            QCOMPARE(files->read(u"book/00008_en.kii"_s), audioFile(8));
        }
        QCOMPARE(pen().titles().first().version, 6);
        QCOMPARE(files->names(u"book"_s).size(), 3);
    }

    void reissuedTitleKeepsOldNumber()
    {
        server->files[u"2/8/6/00008_en.kii"_s] = audioFile(5164);
        QCOMPARE(run({u"add"_s, u"8"_s}).code, 0);
    }

    void cancelLeavesNothingBehind()
    {
        const Title title = Server::fetchTitles({8}).value(8);
        QVERIFY_THROWS_EXCEPTION(Cancelled, pen().install(title, {}, [] { return true; }));
        // In the middle of the download, too
        bool stop = false;
        QVERIFY_THROWS_EXCEPTION(Cancelled, pen().install(title, [&stop](qint64, qint64) { stop = true; },
                                                          [&stop] { return stop; }));
        QCOMPARE(files->names(u"book"_s), QStringList());
    }

    void fullPen()
    {
        const Title title = Server::fetchTitles({8}).value(8);
        QVERIFY(errorOf([&] { FullPen(files->root()).install(title); }).contains(u"Not enough room"_s));
        QCOMPARE(files->names(u"book"_s), QStringList());
    }

    void removesOnlyTheTitle()
    {
        run({u"sync"_s, u"--yes"_s});
        files->write(u"book/notes.kii"_s, "other");
        QCOMPARE(run({u"remove"_s, u"8"_s}).code, 1); // no --yes, no terminal
        QCOMPARE(run({u"remove"_s, u"8"_s, u"--yes"_s}).code, 0);
        QCOMPARE(files->names(u"book"_s), QStringList({u"09662_en.kii"_s, u"09662_en.txt"_s, u"notes.kii"_s}));
        QCOMPARE(run({u"remove"_s, u"8"_s, u"--yes"_s}).code, 1);
    }

    void upperCaseNames()
    {
        files->write(u"book/00008_EN.KII"_s, "old");
        run({u"add"_s, u"8"_s});
        QCOMPARE(files->names(u"book"_s), QStringList({u"00008_EN.KII"_s, u"00008_en.png"_s, u"00008_en.txt"_s}));
        QCOMPARE(files->read(u"book/00008_EN.KII"_s), audioFile(8));
    }

    void audioRoundTrip()
    {
        const QString source = files->outside(u"Lied: 1?.mp3"_s);
        FakePen::put(source, "music");
        QCOMPARE(run({u"mp3"_s, u"add"_s, source}).code, 0);
        QCOMPARE(files->names(u"mp3"_s), QStringList({u"Lied_ 1_.mp3"_s}));
        QVERIFY(run({u"mp3"_s, u"add"_s, source}).err.contains(u"already"_s));
        QCOMPARE(run({u"mp3"_s, u"add"_s, u"--replace"_s, source}).code, 0);
        const QString out = files->outside(u"out"_s);
        QCOMPARE(run({u"mp3"_s, u"get"_s, u"--to"_s, out}).code, 0);
        QCOMPARE(readBytes(out + u"/Lied_ 1_.mp3"_s), "music");
        QCOMPARE(run({u"mp3"_s, u"get"_s, u"--to"_s, out}).code, 1);
        QCOMPARE(run({u"mp3"_s, u"remove"_s, u"Lied_ 1_.mp3"_s, u"--yes"_s}).code, 0);
        QCOMPARE(files->names(u"mp3"_s), QStringList());
    }

    void audioRefusesBadInput()
    {
        const QString text = files->outside(u"notes.txt"_s);
        FakePen::put(text, "x");
        QVERIFY(run({u"mp3"_s, u"add"_s, text}).err.contains(u"only MP3 and WAV"_s));
        QCOMPARE(run({u"mp3"_s, u"remove"_s, u"../configure/tbd.txt"_s, u"--yes"_s}).code, 1);
        QCOMPARE(files->names(u"configure"_s).size(), 2);
        QCOMPARE(run({u"rec"_s, u"list"_s}).code, 0);
    }

    void recordingsMakeTheirFolder()
    {
        const QString wav = files->outside(u"15001.wav"_s);
        FakePen::put(wav, "RIFF");
        QCOMPARE(run({u"rec"_s, u"add"_s, wav}).code, 0);
        QCOMPARE(files->names(u"diyrecord"_s), QStringList({u"15001.wav"_s}));
        // Onto itself: it must not be emptied
        QCOMPARE(run({u"rec"_s, u"add"_s, u"--replace"_s, files->path(u"diyrecord/15001.wav"_s)}).code, 1);
        QCOMPARE(files->read(u"diyrecord/15001.wav"_s), "RIFF");
    }

    void serverDown()
    {
        server->close();
        const Result result = run({u"sync"_s, u"--yes"_s});
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(u"did not answer"_s));
        QCOMPARE(pen().pending(), QList<int>({8, 9662}));
    }

    void planChangesNothing()
    {
        run({u"sync"_s, u"--yes"_s});
        files->write(u"configure/tbd.txt"_s, records({8}));
        const SyncPlan plan = planSync(pen());
        QCOMPARE(plan.jobs.size(), 1);
        QCOMPARE(plan.jobs[0].reason, u"requested again by the pen"_s);
        QCOMPARE(files->read(u"configure/tbd.txt"_s), records({8}));
    }

    void recognisesUnmountedPen()
    {
        QCOMPARE(Drive::unmountedPens(R"({"blockdevices": [
            {"path": "/dev/sda", "model": "SN95300 USB DISK", "children": [
                {"path": "/dev/sda1", "fstype": "vfat", "model": null, "mountpoint": null}]},
            {"path": "/dev/sdb", "model": "Other", "children": [
                {"path": "/dev/sdb1", "fstype": "vfat", "label": null}]},
            {"path": "/dev/sdc", "model": "SN95300 USB DISK", "children": [
                {"path": "/dev/sdc1", "fstype": "vfat", "mountpoint": "/media/x"}]}]})"),
                 QList<QString>({u"/dev/sda1"_s}));
    }

    void firmware()
    {
        const QByteArray settings = files->read(u"configure/settings.ini"_s);
        QVERIFY(run({u"firmware"_s}).out.contains(u"newest is 94"_s));
        QCOMPARE(files->names(u"configure"_s), QStringList({u"settings.ini"_s, u"tbd.txt"_s}));
        files->write(u"configure/firmwareV93.bin"_s, "old");
        server->drops[u"software/firmwareV94.bin"_s] = 1;
        const Result result = run({u"firmware"_s, u"--install"_s, u"--yes"_s});
        QCOMPARE(result.err, QString());
        QVERIFY(result.out.contains(u"not installed yet"_s));
        // Only what is outdated, and the settings as they were
        QCOMPARE(files->names(u"configure"_s), QStringList({u"firmwareV94.bin"_s, u"settings.ini"_s, u"tbd.txt"_s}));
        QCOMPARE(files->read(u"configure/firmwareV94.bin"_s), firmwareFile());
        QCOMPARE(files->read(u"configure/settings.ini"_s), settings);
        QCOMPARE(pen().waitingFirmware(), 94);
        QVERIFY(run({u"status"_s}).out.contains(u"version 94 is ready"_s));
        // The pen has installed it
        files->write(u"configure/settings.ini"_s, QByteArray(settings).replace("=90", "=94"));
        QVERIFY(!pen().waitingFirmware());
        QVERIFY(run({u"firmware"_s, u"--install"_s}).out.contains(u"newest firmware already"_s));
    }

    void backupAndRestore()
    {
        files->write(u"mp3/Lied.mp3"_s, "music");
        files->write(u"book/00008_en.kii"_s, audioFile(8));
        files->write(u"configure/firmwareV94.bin"_s, "waiting");
        files->write(u"configure/log.txt"_s, records({8}));
        const Backup saved = Backup::make(pen(), Backup::defaultParent());
        QCOMPARE(saved.fileCount(), 5);
        QVERIFY(saved.hasFirmware());
        QCOMPARE(saved.versions().firmware, 90);
        QCOMPARE(readBytes(saved.folder() + u"/firmwareV90.bin"_s), firmwareFile());
        QCOMPARE(readBytes(saved.folder() + u"/pen/mp3/Lied.mp3"_s), QByteArray("music"));
        QCOMPARE(saved.restore(pen()), 0);

        files->write(u"mp3/Lied.mp3"_s, "MUSIC"); // same size
        files->write(u"mp3/Neu.mp3"_s, "new");
        files->write(u"configure/log.txt"_s, records({8, 8}));
        QDir(files->path(u"book"_s)).removeRecursively();
        const Result result = run({u"restore"_s, u"--yes"_s});
        QCOMPARE(result.err, QString());
        QVERIFY(result.out.contains(u"Files put back: 2"_s));
        QCOMPARE(files->read(u"mp3/Lied.mp3"_s), QByteArray("music"));
        QCOMPARE(files->read(u"mp3/Neu.mp3"_s), QByteArray("new"));
        QCOMPARE(files->read(u"book/00008_en.kii"_s), audioFile(8));
        QCOMPARE(files->read(u"configure/log.txt"_s), records({8, 8})); // the pen's own lists stay
    }

    void damagedBackupLeavesPenAlone()
    {
        files->write(u"mp3/A.mp3"_s, "one");
        files->write(u"mp3/B.mp3"_s, "two");
        const Backup saved = Backup::make(pen(), Backup::defaultParent());
        FakePen::put(saved.folder() + u"/pen/mp3/B.mp3"_s, "TWO");
        FakePen::put(saved.folder() + u"/firmwareV90.bin"_s, "x");
        removeFile(files->path(u"mp3/A.mp3"_s));
        removeFile(files->path(u"mp3/B.mp3"_s));
        QVERIFY(run({u"restore"_s, u"--yes"_s}).err.contains(u"damaged"_s));
        QCOMPARE(files->names(u"mp3"_s), QStringList());
        Pen changed = pen();
        QVERIFY_THROWS_EXCEPTION(BookiiError, saved.stageFirmware(changed));
        QCOMPARE(files->names(u"configure"_s).size(), 2);

        // A backup cannot reach outside the pen
        const QString index = saved.folder() + u"/backup.json"_s;
        FakePen::put(index, readBytes(index).replace("mp3/A.mp3", "../A.mp3"));
        QVERIFY_THROWS_EXCEPTION(BookiiError, Backup(saved.folder()));
        QVERIFY(Backup::all(Backup::defaultParent()).isEmpty());
    }

    void brokenOffBackupIsRemoved()
    {
        files->write(u"mp3/A.mp3"_s, "one");
        int asked = 0;
        QVERIFY_THROWS_EXCEPTION(Cancelled, Backup::make(pen(), Backup::defaultParent(), {}, [&asked] { return ++asked > 4; }));
        QCOMPARE(QDir(Backup::defaultParent()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot), QStringList());
        QVERIFY(run({u"restore"_s}).err.contains(u"no backups"_s));
    }

    void oldFirmwareGoesBack()
    {
        QCOMPARE(run({u"firmware"_s, u"--install"_s, u"--yes"_s}).code, 0);
        QCOMPARE(Backup::all(Backup::defaultParent()).size(), 1);
        QVERIFY(run({u"restore"_s, u"--firmware"_s, u"--yes"_s}).err.contains(u"has firmware 90 already"_s));
        files->write(u"configure/settings.ini"_s, "firmwareVersion=94\r\nImageVersion=92\r\n");
        const Result result = run({u"restore"_s, u"--firmware"_s, u"--yes"_s});
        QCOMPARE(result.err, QString());
        QCOMPARE(files->names(u"configure"_s), QStringList({u"firmwareV90.bin"_s, u"settings.ini"_s, u"tbd.txt"_s}));
        QCOMPARE(pen().systemVersions().firmware, 94); // the pen says itself what it has
        QCOMPARE(pen().waitingFirmware(), 90);
    }

    void noUpdateWithoutWayBack()
    {
        server->files.remove(u"software/firmwareV90.bin"_s);
        const Result result = run({u"firmware"_s, u"--install"_s, u"--yes"_s});
        QCOMPARE(result.code, 1);
        QVERIFY(result.err.contains(u"--no-way-back"_s));
        QVERIFY(!pen().waitingFirmware());
        QCOMPARE(Backup::all(Backup::defaultParent()).size(), 1); // the files are saved all the same
        QVERIFY(run({u"backups"_s}).out.contains(u"its file is missing"_s));
        QCOMPARE(run({u"firmware"_s, u"--install"_s, u"--yes"_s, u"--no-way-back"_s}).code, 0);
        QCOMPARE(pen().waitingFirmware(), 94);
    }

    void firmwareWithImage()
    {
        files->write(u"configure/settings.ini"_s, "firmwareVersion=90\r\nImageVersion=60\r\n");
        QCOMPARE(run({u"firmware"_s, u"--install"_s, u"--yes"_s}).code, 0);
        QCOMPARE(files->names(u"configure"_s), QStringList({u"firmwareV94.bin"_s, u"imageisoV92.iso"_s,
                                                            u"settings.ini"_s, u"tbd.txt"_s}));
        QCOMPARE(files->read(u"configure/imageisoV92.iso"_s), imageFile());
    }

    void badFirmwareLeavesPenAlone()
    {
        files->write(u"configure/settings.ini"_s, "firmwareVersion=90\r\nImageVersion=60\r\n");
        const QString name = u"software/firmwareV94.bin"_s;
        QByteArray flipped = firmwareFile();
        flipped[0x1234] = 'g'; // one byte inside a module
        for (const QByteArray &bad : {QByteArray("<html>") + QByteArray(40'000, ' '), flipped, firmwareFile().first(4096)}) {
            server->files[name] = bad;
            QCOMPARE(run({u"firmware"_s, u"--install"_s, u"--yes"_s}).code, 1);
        }
        server->files[name] = firmwareFile();
        server->files[u"software/imageisoV92.iso"_s] = "<html>";
        QCOMPARE(run({u"firmware"_s, u"--install"_s, u"--yes"_s}).code, 1);
        QCOMPARE(files->names(u"configure"_s), QStringList({u"settings.ini"_s, u"tbd.txt"_s}));
    }

    void cancelledFirmwareIsTakenBack()
    {
        bool stop = false;
        const StepProgress progress = [&stop](const QString &name) -> Progress {
            return [&stop, copying = name.startsWith(u"Copying"_s)](qint64, qint64) { stop = copying; };
        };
        QVERIFY_THROWS_EXCEPTION(Cancelled, pen().stageFirmware({94, 92}, progress, [&stop] { return stop; }));
        QCOMPARE(files->names(u"configure"_s), QStringList({u"settings.ini"_s, u"tbd.txt"_s}));
    }

    void usageReport()
    {
        const QByteArray log = records({9677, 9677, 862});
        files->write(u"configure/log.txt"_s, log);
        QCOMPARE(run({u"report"_s}).code, 1); // no --yes, no terminal: nothing is sent
        QVERIFY(server->reports.isEmpty());
        server->reportStatus = 500;
        QCOMPARE(run({u"report"_s, u"--yes"_s}).code, 1);
        QCOMPARE(server->reports.size(), 1); // and not again by itself
        QCOMPARE(files->read(u"configure/log.txt"_s), log);
        server->reportStatus = 200;
        QVERIFY(run({u"report"_s, u"--yes"_s}).out.contains(u"2 x Title 9677"_s));
        QCOMPARE(server->reports.last().path, u"/api/penStatistics/123"_s);
        QCOMPARE(server->reports.last().type, "application/json");
        QCOMPARE(server->reports.last().numbers, QJsonArray({u"9677"_s, u"9677"_s, u"862"_s}));
        QCOMPARE(files->read(u"configure/log.txt"_s), QByteArray());
        QVERIFY(run({u"report"_s, u"--yes"_s}).out.contains(u"empty"_s));
        QCOMPARE(server->reports.size(), 2);
    }

    void nothingIsReportedByItself()
    {
        files->write(u"configure/log.txt"_s, records({9677}));
        for (const QStringList &command : QList<QStringList>{{u"status"_s}, {u"sync"_s, u"--yes"_s}, {u"add"_s, u"8"_s}, {u"firmware"_s}})
            run(command);
        QVERIFY(server->reports.isEmpty());
    }

    void ejectRefusesPlainFolder() { QVERIFY(run({u"eject"_s}).err.contains(u"not a connected pen"_s)); }

    void search()
    {
        const QString out = run({u"search"_s, u"buch"_s, u"9662"_s}).out;
        QVERIFY(out.contains(u"09662"_s));
        QVERIFY(!out.contains(u"00008"_s));
        QVERIFY(run({u"search"_s, u"nowhere"_s}).err.contains(u"Nothing found"_s));
    }

    void badCommands()
    {
        for (const QStringList &command : QList<QStringList>{{u"dance"_s}, {u"--dance"_s}, {}, {u"add"_s}, {u"add"_s, u"x"_s},
                                                             {u"add"_s, u"0"_s}, {u"mp3"_s, u"sing"_s}, {u"mp3"_s, u"remove"_s}})
            QCOMPARE(run(command).code, 1);
        QCOMPARE(run({u"--help"_s}).code, 0);
    }
};

QTEST_GUILESS_MAIN(TestPen)
#include "tst_pen.moc"
