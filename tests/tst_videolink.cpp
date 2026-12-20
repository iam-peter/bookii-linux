#include "core/videolink.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVirtualObject>
#include <QProcess>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {

const QString kAdapter = u"/org/bluez/hci0"_s;
const QString kPen = u"/org/bluez/hci0/dev_1"_s;
const QString kValue = u"/org/bluez/hci0/dev_1/service1/char1"_s;
const QByteArray kUrl = "https://www.bookii-streamingservice.de/files/Bookii_ohne_Audio.mp4";

QList<QByteArray> messages(const QByteArray &text, int size = 17)
{
    QList<QByteArray> parts;
    const int total = int((text.size() + size - 1) / size);
    for (int i = 0; i < total; ++i)
        parts.append(QByteArray("\xaa") + char(total) + char(i) + text.mid(i * size, size));
    return parts;
}

// Answers like BlueZ: a pen known from earlier that is out of reach, and
// someone else's headset
class FakeBluez : public QDBusVirtualObject
{
public:
    explicit FakeBluez(const QDBusConnection &bus) : m_bus(bus) {}

    QStringList calls;
    bool powered = true;
    int failingConnects = 0;

    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override
    {
        const QString method = message.member();
        calls.append(method);
        if (method == u"GetManagedObjects") {
            VideoLink::Objects objects;
            objects[QDBusObjectPath(kAdapter)] = {{u"org.bluez.Adapter1"_s, {{u"Powered"_s, powered}}}};
            objects[QDBusObjectPath(kPen)] = {{u"org.bluez.Device1"_s, {{u"Name"_s, u"BOOKii"_s}}}};
            objects[QDBusObjectPath(kAdapter + u"/dev_2"_s)] = {
                {u"org.bluez.Device1"_s, {{u"Name"_s, u"Headset"_s}, {u"RSSI"_s, QVariant::fromValue(short(-40))}}}};
            connection.send(message.createReply(QVariant::fromValue(objects)));
            return true;
        }
        if (method == u"Connect" && failingConnects > 0) {
            --failingConnects;
            connection.send(message.createErrorReply(u"org.bluez.Error.Failed"_s, u"le-connection-abort"_s));
            return true;
        }
        connection.send(message.createReply());
        if (method == u"Connect") {
            QDBusMessage added = QDBusMessage::createSignal(u"/"_s, u"org.freedesktop.DBus.ObjectManager"_s, u"InterfacesAdded"_s);
            const VideoLink::Interfaces interfaces{
                {u"org.bluez.GattCharacteristic1"_s, {{u"UUID"_s, u"0000fff1-0000-1000-8000-00805f9b34fb"_s}}}};
            added << QVariant::fromValue(QDBusObjectPath(kValue)) << QVariant::fromValue(interfaces);
            m_bus.send(added);
            change(kPen, u"org.bluez.Device1"_s, {{u"Connected"_s, true}});
            change(kPen, u"org.bluez.Device1"_s, {{u"ServicesResolved"_s, true}});
        }
        return true;
    }

    void change(const QString &path, const QString &interface, const QVariantMap &values)
    {
        QDBusMessage changed = QDBusMessage::createSignal(path, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
        changed << interface << values << QStringList();
        m_bus.send(changed);
    }
    void appear() { change(kPen, u"org.bluez.Device1"_s, {{u"RSSI"_s, QVariant::fromValue(short(-50))}}); }

private:
    QDBusConnection m_bus;
};

} // namespace

class TestVideoLink : public QObject
{
    Q_OBJECT

    QProcess m_daemon;
    QString m_address;

private slots:
    void initTestCase()
    {
        m_daemon.start(u"dbus-daemon"_s, {u"--session"_s, u"--nofork"_s, u"--print-address"_s});
        QVERIFY(m_daemon.waitForReadyRead(5000));
        m_address = QString::fromLatin1(m_daemon.readLine().trimmed());
        qDBusRegisterMetaType<VideoLink::Interfaces>();
        qDBusRegisterMetaType<VideoLink::Objects>();
    }
    void cleanupTestCase()
    {
        m_daemon.kill();
        m_daemon.waitForFinished();
    }

    void addresses()
    {
        const auto feed = [](const QList<QByteArray> &all) {
            AddressReader reader;
            QList<QUrl> found;
            for (const QByteArray &message : all) {
                if (const QUrl url = reader.feed(message); !url.isEmpty())
                    found.append(url);
            }
            return found;
        };
        const QUrl url(QString::fromLatin1(kUrl));
        const QList<QByteArray> parts = messages(kUrl);
        QCOMPARE(feed(parts), QList<QUrl>({url}));
        QCOMPARE(feed(parts + parts), QList<QUrl>({url, url}));
        // Broken off and started again
        QCOMPARE(feed(parts.first(2) + parts), QList<QUrl>({url}));
        // The pen says in between that it is alive, or which title was tapped
        QCOMPARE(feed(QList<QByteArray>{"\xbb\xa1"} + parts.first(2) + QList<QByteArray>{"\xbb\xa1", "\xcc\x25\x3e"}
                      + parts.sliced(2)), QList<QUrl>({url}));
        // A part went missing: better no address than a wrong one
        QCOMPARE(feed(parts.first(1) + parts.sliced(2)), QList<QUrl>());
        QCOMPARE(feed(parts.first(1) + parts.sliced(2) + parts), QList<QUrl>({url}));
        QCOMPARE(feed(messages("https%3A//a.de/b.mp4")), QList<QUrl>({QUrl(u"https://a.de/b.mp4"_s)}));
        QCOMPARE(feed({"", "\xaa", QByteArray("\xaa\0\0x", 4), "\x01\x02"}), QList<QUrl>());
        for (const char *bad : {"file:///etc/passwd", "javascript:alert(1)", "https://", "smb://a/b", "--help"})
            QCOMPARE(feed(messages(bad)), QList<QUrl>());
    }

    void videoAndReconnect()
    {
        QDBusConnection server = QDBusConnection::connectToBus(m_address, u"bluez"_s);
        QVERIFY(server.registerService(u"org.bluez"_s));
        FakeBluez bluez(server);
        bluez.failingConnects = 1;
        QVERIFY(server.registerVirtualObject(u"/"_s, &bluez, QDBusConnection::SubPath));

        VideoLink link(QDBusConnection::connectToBus(m_address, u"app"_s));
        QSignalSpy states(&link, &VideoLink::stateChanged), videos(&link, &VideoLink::videoFound), ended(&link, &VideoLink::ended);
        const auto said = [&states](const QString &text) {
            return std::count_if(states.begin(), states.end(), [&text](const QVariantList &state) {
                return state[0].toString().contains(text);
            });
        };
        link.start();
        QTRY_VERIFY(bluez.calls.contains(u"StartDiscovery"_s));
        QVERIFY(!bluez.calls.contains(u"Connect"_s)); // not in reach, and no headset either
        bluez.appear();
        QTRY_COMPARE(said(u"Trying again"_s), 1);
        bluez.appear();
        QTRY_COMPARE(said(u"Connected"_s), 1);
        for (const QByteArray &message : messages(kUrl))
            bluez.change(kValue, u"org.bluez.GattCharacteristic1"_s, {{u"Value"_s, message}});
        QTRY_COMPARE(videos.size(), 1);
        QCOMPARE(videos[0][0].toUrl(), QUrl(QString::fromLatin1(kUrl)));
        bluez.change(kPen, u"org.bluez.Device1"_s, {{u"Connected"_s, false}, {u"ServicesResolved"_s, false}});
        QTRY_COMPARE(said(u"has gone"_s), 1);
        bluez.appear();
        QTRY_COMPARE(said(u"Connected"_s), 2);
        link.stop();
        QTRY_VERIFY(bluez.calls.contains(u"Disconnect"_s));
        QVERIFY(ended.isEmpty());

        bluez.powered = false;
        link.start();
        QTRY_COMPARE(ended.size(), 1);
        QVERIFY(said(u"switched off"_s));
        server.unregisterService(u"org.bluez"_s);
    }

    void noBluetooth()
    {
        VideoLink link(QDBusConnection::connectToBus(m_address, u"app2"_s));
        QSignalSpy ended(&link, &VideoLink::ended);
        link.start();
        QTRY_COMPARE(ended.size(), 1);
    }
};

QTEST_GUILESS_MAIN(TestVideoLink)
#include "tst_videolink.moc"
