#pragma once

#include <QDBusConnection>
#include <QDBusObjectPath>
#include <QMap>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

#include <functional>

// Puts a web address together from the pen's Bluetooth messages: 0xAA, number
// of parts, part number (from 0), ASCII text is one part. Others (0xBB: alive
// or switching off, 0xCC: the tapped title) carry no address.
class AddressReader
{
public:
    // The address once it is complete, otherwise an empty one
    QUrl feed(const QByteArray &message);

private:
    QByteArray m_text;
    int m_next = 0;
    int m_total = 0;
};

// A web address that is safe to open, or an empty one: what the pen sends is
// not trusted.
QUrl webAddress(const QByteArray &text);

// Videos from books: the pen sends their address over Bluetooth LE. Finds the
// pen through BlueZ, stays connected and reports the addresses.
class VideoLink : public QObject
{
    Q_OBJECT

public:
    using Interfaces = QMap<QString, QVariantMap>;
    using Objects = QMap<QDBusObjectPath, Interfaces>;

    explicit VideoLink(const QDBusConnection &bus = QDBusConnection::systemBus(), QObject *parent = nullptr);
    ~VideoLink() override;

    void start();
    void stop();

signals:
    void stateChanged(const QString &text);
    void videoFound(const QUrl &url);
    // It gave up; the last state says why
    void ended();

private slots:
    void added(const QDBusObjectPath &path, const VideoLink::Interfaces &interfaces);
    void removed(const QDBusObjectPath &path, const QStringList &interfaces);
    void propertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &gone,
                           const QDBusMessage &message);

private:
    using Done = std::function<void(const QDBusMessage &)>;
    void call(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments = {},
              const Done &done = {}, const Done &failed = {});
    void fail(const QString &text);
    void search();
    void lookAt(const QString &path);
    void listen();
    QVariant property(const QString &path, const QString &interface, const QString &name) const;

    QDBusConnection m_bus;
    QMap<QString, Interfaces> m_objects;
    QString m_adapter;
    QString m_device;
    QString m_characteristic;
    AddressReader m_address;
    bool m_running = false;
};

Q_DECLARE_METATYPE(VideoLink::Interfaces)
Q_DECLARE_METATYPE(VideoLink::Objects)
