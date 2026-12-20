#include "videolink.h"

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>

using namespace Qt::StringLiterals;

namespace {

const QString kBluez = u"org.bluez"_s;
const QString kAdapter = u"org.bluez.Adapter1"_s;
const QString kDevice = u"org.bluez.Device1"_s;
const QString kGatt = u"org.bluez.GattCharacteristic1"_s;
const QString kProperties = u"org.freedesktop.DBus.Properties"_s;
const QString kObjects = u"org.freedesktop.DBus.ObjectManager"_s;
const QString kCharacteristic = u"0000fff1-0000-1000-8000-00805f9b34fb"_s;

} // namespace

// --- addresses --------------------------------------------------------------

QUrl AddressReader::feed(const QByteArray &message)
{
    if (message.size() < 3 || uchar(message[0]) != 0xaa)
        return {};
    const int total = uchar(message[1]), index = uchar(message[2]);
    if (index == 0) {
        m_text.clear();
        m_next = 0;
        m_total = total;
    }
    if (index != m_next || total != m_total || index >= total) {
        m_next = m_total = -1; // a part is missing: wait for the next start
        return {};
    }
    m_text += message.sliced(3);
    ++m_next;
    return m_next == m_total ? webAddress(m_text) : QUrl();
}

QUrl webAddress(const QByteArray &text)
{
    QByteArray address;
    for (const char c : text) {
        if (c > 0)
            address += c;
    }
    address = address.trimmed().replace("%3A", ":").replace("%3a", ":");
    const QUrl url(QString::fromLatin1(address), QUrl::TolerantMode);
    const bool web = url.scheme() == u"http" || url.scheme() == u"https";
    return url.isValid() && web && !url.host().isEmpty() ? url : QUrl();
}

// --- the pen ----------------------------------------------------------------

VideoLink::VideoLink(const QDBusConnection &bus, QObject *parent) : QObject(parent), m_bus(bus)
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
}

VideoLink::~VideoLink() { stop(); }

void VideoLink::start()
{
    if (m_running)
        return;
    m_running = true;
    m_objects.clear();
    m_adapter.clear();
    m_device.clear();
    m_characteristic.clear();
    if (!m_bus.isConnected())
        return fail(tr("Bluetooth is not available: %1").arg(m_bus.lastError().message()));
    m_bus.connect(kBluez, {}, kObjects, u"InterfacesAdded"_s, this,
                  SLOT(added(QDBusObjectPath,VideoLink::Interfaces)));
    m_bus.connect(kBluez, {}, kObjects, u"InterfacesRemoved"_s, this, SLOT(removed(QDBusObjectPath,QStringList)));
    m_bus.connect(kBluez, {}, kProperties, u"PropertiesChanged"_s, this,
                  SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
    call(u"/"_s, kObjects, u"GetManagedObjects"_s, {},
         [this](const QDBusMessage &reply) {
             const auto objects = qdbus_cast<Objects>(reply.arguments().value(0));
             for (auto it = objects.begin(); it != objects.end(); ++it)
                 m_objects.insert(it.key().path(), it.value());
             bool anyAdapter = false;
             for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
                 if (!it->contains(kAdapter))
                     continue;
                 anyAdapter = true;
                 if (m_adapter.isEmpty() && property(it.key(), kAdapter, u"Powered"_s).toBool())
                     m_adapter = it.key();
             }
             if (!anyAdapter)
                 fail(tr("This computer has no Bluetooth, or it is switched off."));
             else if (m_adapter.isEmpty())
                 fail(tr("Bluetooth is switched off. Please switch it on first."));
             else
                 search();
         },
         [this](const QDBusMessage &error) { fail(tr("Bluetooth is not available: %1").arg(error.errorMessage())); });
}

void VideoLink::stop()
{
    if (!m_running)
        return;
    if (!m_device.isEmpty())
        call(m_device, kDevice, u"Disconnect"_s);
    else if (!m_adapter.isEmpty())
        call(m_adapter, kAdapter, u"StopDiscovery"_s);
    m_running = false;
    m_bus.disconnect(kBluez, {}, kObjects, u"InterfacesAdded"_s, this,
                     SLOT(added(QDBusObjectPath,VideoLink::Interfaces)));
    m_bus.disconnect(kBluez, {}, kObjects, u"InterfacesRemoved"_s, this, SLOT(removed(QDBusObjectPath,QStringList)));
    m_bus.disconnect(kBluez, {}, kProperties, u"PropertiesChanged"_s, this,
                     SLOT(propertiesChanged(QString,QVariantMap,QStringList,QDBusMessage)));
}

void VideoLink::fail(const QString &text)
{
    stop();
    emit stateChanged(text);
    emit ended();
}

void VideoLink::call(const QString &path, const QString &interface, const QString &method,
                     const QVariantList &arguments, const Done &done, const Done &failed)
{
    QDBusMessage message = QDBusMessage::createMethodCall(kBluez, path, interface, method);
    message.setArguments(arguments);
    if (!done && !failed) {
        m_bus.send(message);
        return;
    }
    // Connecting can take BlueZ the better part of a minute
    auto *watcher = new QDBusPendingCallWatcher(m_bus.asyncCall(message, 60'000), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, watcher, done, failed] {
        watcher->deleteLater();
        const Done &next = watcher->isError() ? failed : done;
        if (m_running && next)
            next(watcher->reply());
    });
}

QVariant VideoLink::property(const QString &path, const QString &interface, const QString &name) const
{
    return m_objects.value(path).value(interface).value(name);
}

// --- what BlueZ knows

void VideoLink::added(const QDBusObjectPath &path, const Interfaces &interfaces)
{
    for (auto it = interfaces.begin(); it != interfaces.end(); ++it)
        m_objects[path.path()][it.key()].insert(it.value());
    lookAt(path.path());
}

void VideoLink::removed(const QDBusObjectPath &path, const QStringList &interfaces)
{
    for (const QString &interface : interfaces)
        m_objects[path.path()].remove(interface);
    if (path.path() == m_adapter && interfaces.contains(kAdapter))
        fail(tr("Bluetooth was switched off."));
}

void VideoLink::propertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &,
                                  const QDBusMessage &message)
{
    const QString path = message.path();
    m_objects[path][interface].insert(changed);
    if (!m_characteristic.isEmpty() && path == m_characteristic && interface == kGatt) {
        if (changed.contains(u"Value"_s)) {
            if (const QUrl url = m_address.feed(changed.value(u"Value"_s).toByteArray()); !url.isEmpty())
                emit videoFound(url);
        }
    } else if (path == m_adapter && interface == kAdapter && changed.contains(u"Powered"_s)
               && !changed.value(u"Powered"_s).toBool()) {
        fail(tr("Bluetooth was switched off."));
    } else if (!m_device.isEmpty() && path == m_device && interface == kDevice) {
        if (changed.contains(u"Connected"_s) && !changed.value(u"Connected"_s).toBool()) {
            m_device.clear();
            m_characteristic.clear();
            m_objects[path][kDevice].remove(u"RSSI"_s);
            emit stateChanged(tr("The pen has gone. Switch it on again to reconnect."));
            search();
        } else if (changed.value(u"ServicesResolved"_s).toBool()) {
            listen();
        }
    } else {
        lookAt(path);
    }
}

// --- the steps

void VideoLink::search()
{
    emit stateChanged(tr("Looking for the pen. Please switch it on."));
    const auto started = [this](const QDBusMessage &) {
        const QStringList paths = m_objects.keys();
        for (const QString &path : paths)
            lookAt(path);
    };
    call(m_adapter, kAdapter, u"SetDiscoveryFilter"_s, {QVariantMap{{u"Transport"_s, u"le"_s}}});
    call(m_adapter, kAdapter, u"StartDiscovery"_s, {}, started, [this, started](const QDBusMessage &error) {
        if (error.errorName() == u"org.bluez.Error.InProgress")
            started(error);
        else
            fail(tr("Bluetooth search failed: %1").arg(error.errorMessage()));
    });
}

// Connects if this is a pen that is in reach
void VideoLink::lookAt(const QString &path)
{
    if (!m_device.isEmpty() || m_adapter.isEmpty() || !path.startsWith(m_adapter + u'/')
        || !m_objects.value(path).contains(kDevice))
        return;
    QString name = property(path, kDevice, u"Name"_s).toString();
    if (name.isEmpty())
        name = property(path, kDevice, u"Alias"_s).toString();
    const bool inReach = property(path, kDevice, u"RSSI"_s).isValid()
                         || property(path, kDevice, u"Connected"_s).toBool();
    if (!inReach || !name.startsWith(u"BOOKII"_s, Qt::CaseInsensitive))
        return;
    m_device = path;
    emit stateChanged(tr("Connecting to %1…").arg(name));
    call(m_adapter, kAdapter, u"StopDiscovery"_s);
    call(path, kDevice, u"Connect"_s, {}, [this](const QDBusMessage &) { listen(); },
         [this, path](const QDBusMessage &) {
             m_device.clear();
             m_objects[path][kDevice].remove(u"RSSI"_s); // wait until it shows up again
             emit stateChanged(tr("Could not connect to the pen. Trying again."));
             search();
         });
}

void VideoLink::listen()
{
    if (!m_characteristic.isEmpty() || m_device.isEmpty()
        || !property(m_device, kDevice, u"ServicesResolved"_s).toBool())
        return;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (!it.key().startsWith(m_device + u'/')
            || property(it.key(), kGatt, u"UUID"_s).toString().compare(kCharacteristic, Qt::CaseInsensitive) != 0)
            continue;
        m_characteristic = it.key();
        m_address = {};
        call(m_characteristic, kGatt, u"StartNotify"_s, {},
             [this](const QDBusMessage &) { emit stateChanged(tr("Connected. Tap a video symbol in the book.")); },
             [this](const QDBusMessage &error) {
                 fail(tr("The pen refused the connection: %1").arg(error.errorMessage()));
             });
        return;
    }
    fail(tr("This pen does not offer videos."));
}
