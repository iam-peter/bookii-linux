#include "core/backup.h"
#include "fakeserver.h"
#include "penmanager.h"

#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

// What the window's buttons do, with a simulated pen and server
class TestWindow : public QObject
{
    Q_OBJECT

    std::unique_ptr<FakeServer> server;
    std::unique_ptr<FakePen> files;

private slots:
    void init()
    {
        server = std::make_unique<FakeServer>();
        files = std::make_unique<FakePen>();
        PenManager::setFixedRoot(files->root());
        Backup::setDefaultParent(files->outside(u"backups"_s));
    }

    void rows()
    {
        RowModel model({u"id"_s, u"name"_s, u"size"_s}, u"name"_s);
        const auto row = [](int id, const QString &name, int size) {
            return QVariantMap{{u"id"_s, id}, {u"name"_s, name}, {u"size"_s, size}, {u"search"_s, name.toLower()}};
        };
        model.setRows({row(1, u"Band 10"_s, 5), row(2, u"Band 9"_s, 7), row(3, u"anders"_s, 6)});
        const auto names = [&model] {
            QStringList all;
            for (int i = 0; i < model.rowCount(); ++i)
                all.append(model.data(model.index(i), model.roleNames().key("name")).toString());
            return all;
        };
        QCOMPARE(names(), QStringList({u"anders"_s, u"Band 9"_s, u"Band 10"_s}));
        model.sortBy(u"size"_s);
        QCOMPARE(names(), QStringList({u"Band 10"_s, u"anders"_s, u"Band 9"_s}));
        model.sortBy(u"size"_s);
        QCOMPARE(names(), QStringList({u"Band 9"_s, u"anders"_s, u"Band 10"_s}));

        model.select(0);
        QCOMPARE(model.current().value(u"id"_s).toInt(), 2);
        model.select(2, true);
        QCOMPARE(model.selected(), QVariantList({2, 1}));
        QVERIFY(model.current().isEmpty());
        model.select(1, false, true);
        QCOMPARE(model.selected(), QVariantList({3, 1}));
        // Rows out of sight must not be acted on
        model.setFilter(u"BAND"_s);
        QCOMPARE(model.count(), 2);
        QCOMPARE(model.total(), 3);
        QVERIFY(model.selected().isEmpty());
        // Read again: the choice stays
        model.select(0);
        model.setRows({row(2, u"Band 9"_s, 8)});
        QCOMPARE(model.selected(), QVariantList({2}));
        model.setRows({});
        QVERIFY(model.selected().isEmpty());
        QCOMPARE(model.move(1), -1);
    }

    void syncAndRemove()
    {
        PenManager pen;
        QSignalSpy planned(&pen, &PenManager::syncPlanned), finished(&pen, &PenManager::finished);
        QTRY_VERIFY(pen.connected());
        QCOMPARE(pen.pendingCount(), 2);
        QCOMPARE(pen.firmware(), 90);
        pen.planSync();
        QVERIFY(pen.busy());
        QTRY_COMPARE(planned.size(), 1);
        QCOMPARE(planned[0][0].toStringList().size(), 2);
        QCOMPARE(files->names(u"book"_s).size(), 0); // only looked
        pen.startSync();
        QTRY_COMPARE(finished.size(), 1);
        QVERIFY(!pen.busy());
        QCOMPARE(pen.titles()->count(), 2); // read again before the word of it
        QCOMPARE(pen.pendingCount(), 0);
        pen.titles()->selectAll();
        QCOMPARE(pen.titles()->selectedNames().size(), 2);
        pen.removeSelected();
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(pen.titles()->count(), 0);
        QCOMPARE(files->names(u"book"_s).size(), 0);
    }

    void catalogue()
    {
        PenManager pen;
        QSignalSpy finished(&pen, &PenManager::finished), failed(&pen, &PenManager::failed);
        QTRY_VERIFY(pen.connected());
        pen.loadCatalogue();
        QTRY_COMPARE(pen.catalogue()->total(), 2);
        pen.catalogue()->setFilter(u"9662"_s);
        pen.catalogue()->select(0);
        QCOMPARE(pen.catalogue()->current().value(u"onPen"_s).toInt(), 0);
        QTRY_VERIFY(!pen.busy());
        pen.installSelected();
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(pen.catalogue()->current().value(u"onPen"_s).toInt(), 4);
        server->files.clear();
        pen.installSelected();
        QTRY_COMPARE(failed.size(), 1);
        QVERIFY(failed[0][1].toString().contains(u"404"_s));
        QCOMPARE(pen.titles()->count(), 1);
    }

    void cancelledDownload()
    {
        PenManager pen;
        QTRY_VERIFY(pen.connected());
        pen.loadCatalogue();
        QTRY_COMPARE(pen.catalogue()->total(), 2);
        QTRY_VERIFY(!pen.busy());
        pen.catalogue()->selectAll();
        QSignalSpy finished(&pen, &PenManager::finished), failed(&pen, &PenManager::failed);
        pen.installSelected();
        pen.cancel();
        QTRY_VERIFY(!pen.busy());
        QTest::qWait(100);
        QVERIFY(finished.isEmpty() && failed.isEmpty());
        QCOMPARE(files->names(u"book"_s).size(), 0);
    }

    void audio()
    {
        const QUrl song = QUrl::fromLocalFile(files->outside(u"Lied.mp3"_s));
        FakePen::put(song.toLocalFile(), "music");
        PenManager pen;
        QSignalSpy finished(&pen, &PenManager::finished), failed(&pen, &PenManager::failed);
        QTRY_VERIFY(pen.connected());
        QVERIFY(pen.alreadyOnPen(u"music"_s, {song}).isEmpty());
        pen.addAudio(u"music"_s, {song});
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(pen.alreadyOnPen(u"music"_s, {song}), QStringList({u"Lied.mp3"_s}));
        const QUrl folder = QUrl::fromLocalFile(files->outside({}));
        QCOMPARE(pen.alreadyIn(folder, {u"Lied.mp3"_s}).size(), 1);
        QDir().mkpath(files->outside(u"copies"_s));
        pen.saveAudio(u"music"_s, {u"Lied.mp3"_s}, QUrl::fromLocalFile(files->outside(u"copies"_s)));
        QTRY_COMPARE(finished.size(), 2);
        QCOMPARE(readBytes(files->outside(u"copies/Lied.mp3"_s)), "music");
        pen.deleteAudio(u"music"_s, {u"Lied.mp3"_s});
        QTRY_COMPARE(finished.size(), 3);
        QCOMPARE(pen.music()->count(), 0);
        pen.deleteAudio(u"music"_s, {u"Lied.mp3"_s});
        QTRY_COMPARE(failed.size(), 1);
    }

    void firmwareAndUsage()
    {
        files->write(u"configure/log.txt"_s, records({8, 8}));
        PenManager pen;
        QSignalSpy checked(&pen, &PenManager::firmwareChecked), staged(&pen, &PenManager::firmwareStaged);
        QSignalSpy usage(&pen, &PenManager::usageRead), finished(&pen, &PenManager::finished);
        QTRY_VERIFY(pen.connected());
        pen.startFirmware(); // not without asking the server first
        QVERIFY(!pen.busy());
        pen.checkFirmware();
        QTRY_COMPARE(checked.size(), 1);
        QCOMPARE(checked[0], QVariantList({true, u"90"_s, u"94"_s}));
        QCOMPARE(files->names(u"configure"_s).size(), 3);
        pen.startFirmware();
        QTRY_COMPARE(staged.size(), 1);
        QCOMPARE(pen.waitingFirmware(), 94);
        pen.readUsage();
        QTRY_COMPARE(usage.size(), 1);
        QCOMPARE(usage[0][0].toStringList(), QStringList({u"2 × Title 8"_s}));
        QVERIFY(server->reports.isEmpty());
        pen.sendUsage();
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(server->reports.size(), 1);
    }

    void backups()
    {
        server->files.remove(u"software/firmwareV90.bin"_s);
        files->write(u"mp3/Lied.mp3"_s, "music");
        PenManager pen;
        QSignalSpy made(&pen, &PenManager::backupMade), finished(&pen, &PenManager::finished);
        QSignalSpy checked(&pen, &PenManager::firmwareChecked), noWayBack(&pen, &PenManager::noWayBack);
        QSignalSpy staged(&pen, &PenManager::firmwareStaged);
        QTRY_VERIFY(pen.connected());
        pen.checkFirmware();
        QTRY_COMPARE(checked.size(), 1);
        pen.startFirmware();
        QTRY_COMPARE(noWayBack.size(), 1);
        QCOMPARE(pen.waitingFirmware(), 0);
        pen.startFirmware(true);
        QTRY_COMPARE(staged.size(), 1);
        QCOMPARE(pen.backups().size(), 1);

        server->files[u"software/firmwareV90.bin"_s] = firmwareFile();
        pen.makeBackup();
        QTRY_COMPARE(made.size(), 1);
        QCOMPARE(pen.backups().size(), 2);
        const QVariantMap newest = pen.backups().first().toMap();
        QVERIFY(newest.value(u"hasFirmware"_s).toBool());
        removeFile(files->path(u"mp3/Lied.mp3"_s));
        pen.restoreBackup(newest.value(u"folder"_s).toString(), false);
        QTRY_COMPARE(finished.size(), 1);
        QCOMPARE(pen.music()->count(), 1);
    }

    void penPulledOut()
    {
        PenManager pen;
        QTRY_VERIFY(pen.connected());
        files.reset();
        QTRY_VERIFY_WITH_TIMEOUT(!pen.connected(), 8000);
        QCOMPARE(pen.titles()->count(), 0);
        files = std::make_unique<FakePen>();
        PenManager::setFixedRoot(files->root());
        QTRY_VERIFY_WITH_TIMEOUT(pen.connected(), 8000);
    }
};

QTEST_MAIN(TestWindow)
#include "tst_window.moc"
