#pragma once

#include "core/pen.h"

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>
#include <QtEndian>

#include <atomic>
#include <mutex>

// A stand-in for the BOOKii server and a simulated pen, with files in the
// form the real ones have.

inline QByteArray audioFile(quint32 mid, int size = 600'000)
{
    QByteArray data(size, '\0');
    const quint32 head[]{0x3b68, 2, 15001, 15100, 100, mid};
    for (int i = 0; i < 6; ++i)
        qToBigEndian(head[i], data.data() + 4 * i);
    for (int i = 24; i < size; ++i)
        data[i] = char(i % 251);
    return data;
}

// A waiting list or usage log as a real pen writes it
inline QByteArray records(const QList<int> &mids)
{
    QByteArray data;
    for (const int mid : mids)
        data += ("MID=" + QByteArray::number(mid)).leftJustified(14, '\0') + "\r\n";
    return data.leftJustified(512, '\0');
}

// With the table of modules and their checksums the real files have
inline QByteArray firmwareFile()
{
    QByteArray data(300'000, 'f');
    data.replace(0, 24, QByteArray(24, '\xff'));
    const QString name = QStringLiteral("SONiX   SN95300 USB DISK");
    data.replace(24, name.size() * 2, QByteArray(reinterpret_cast<const char *>(name.utf16()), name.size() * 2));
    data.replace(0x100, 8, "20359NS ");
    qToLittleEndian<quint16>(2, data.data() + 0x108);
    for (int i = 0; i < 2; ++i) {
        char *entry = data.data() + 0x10a + 16 * i;
        const quint32 words = 5000, start = 0x1000 + 0x4000 * i;
        quint32 sum = 0;
        for (quint32 w = 0; w < words; ++w)
            sum += qFromLittleEndian<quint16>(data.constData() + start + 2 * w);
        qToLittleEndian<quint16>(quint16(0x101 + i), entry);
        qToLittleEndian<quint16>(words, entry + 2);
        qToLittleEndian<quint32>(0x400000 + start / 2, entry + 4);
        qToLittleEndian<quint32>(0, entry + 8);
        qToLittleEndian<quint32>(sum, entry + 12);
    }
    return data;
}

inline QByteArray imageFile()
{
    return QByteArray(32768, '\0') + QByteArray("\x01" "CD001\x01\0", 8) + QByteArray(32, ' ') + "BOOKII_APP"
           + QByteArray(50'000, '\0');
}

struct Report
{
    QString path;
    QByteArray type;
    QJsonArray numbers;
};

class FakeServer : public QTcpServer
{
public:
    struct Media
    {
        int version = 1;
        QString title;
    };
    QMap<int, Media> medias;
    QMap<QString, QByteArray> files;
    QMap<QString, int> drops; // how often a file breaks off after 100 kB
    QList<Report> reports;
    int reportStatus = 200;

    FakeServer()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = nextPendingConnection()) {
                connect(socket, &QTcpSocket::readyRead, socket, [this, socket] { read(socket); });
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        listen(QHostAddress::LocalHost);
        const QString base = QStringLiteral("http://127.0.0.1:%1/").arg(serverPort());
        Server::setBase(base + QStringLiteral("api/"), base + QStringLiteral("files/"));
        Server::setRetryDelay(1);

        medias = {{8, {6, {}}}, {9662, {4, {}}}};
        files = {{QStringLiteral("2/8/6/00008_en.kii"), audioFile(8)},
                 {QStringLiteral("2/8/8_en.png"), "PNG"},
                 {QStringLiteral("2/9662/4/09662_en.kii"), audioFile(9662)},
                 {QStringLiteral("software/firmwareV94.bin"), firmwareFile()},
                 {QStringLiteral("software/firmwareV90.bin"), firmwareFile()},
                 {QStringLiteral("software/imageisoV92.iso"), imageFile()}};
    }

private:
    void read(QTcpSocket *socket)
    {
        QByteArray request = socket->property("request").toByteArray() + socket->readAll();
        socket->setProperty("request", request);
        const qsizetype end = request.indexOf("\r\n\r\n");
        if (end < 0)
            return;
        const auto header = [&request, end](const char *name) {
            const QRegularExpression line(QStringLiteral("\r\n%1: *([^\r\n]*)").arg(QLatin1String(name)),
                                          QRegularExpression::CaseInsensitiveOption);
            return line.match(QString::fromLatin1(request.first(end))).captured(1).toLatin1();
        };
        const QByteArray body = request.sliced(end + 4);
        if (body.size() < header("Content-Length").toInt())
            return;
        socket->setProperty("request", QByteArray());
        const QList<QByteArray> first = request.first(request.indexOf('\r')).split(' ');
        const QUrl url = QUrl::fromEncoded(first[1]);
        const QString path = url.path();
        if (first[0] == "POST") {
            reports.append({path, header("Content-Type"), QJsonDocument::fromJson(body).array()});
            return reply(socket, reportStatus, {});
        }
        if (path.startsWith(QStringLiteral("/api/software/")))
            return reply(socket, 200, path.contains(QStringLiteral("firmware")) ? "94" : "92");
        if (path == QStringLiteral("/api/download/versions/")) {
            QJsonObject versions;
            for (auto it = medias.cbegin(); it != medias.cend(); ++it)
                versions.insert(titleNumber(it.key()), it->version);
            return reply(socket, 200, QJsonDocument(versions).toJson());
        }
        if (path == QStringLiteral("/api/download/medias")) {
            QJsonArray found;
            static const QRegularExpression quoted(QStringLiteral("\"(\\d{5})\""));
            for (const auto &match : quoted.globalMatch(url.query(QUrl::FullyDecoded))) {
                const int mid = match.captured(1).toInt();
                if (!medias.contains(mid))
                    continue;
                const Media media = medias[mid];
                found.append(QJsonObject{
                    {QStringLiteral("mid"), mid},
                    {QStringLiteral("title"), media.title.isEmpty() ? QStringLiteral("Buch %1").arg(mid) : media.title},
                    {QStringLiteral("author"), QStringLiteral("A: B\nC")},
                    {QStringLiteral("isbn"), QStringLiteral("978-3")},
                    {QStringLiteral("volume"), 1},
                    {QStringLiteral("coverUrl"), QStringLiteral(" <img> ")},
                    {QStringLiteral("bookAreaCode"), QStringLiteral("en")},
                    {QStringLiteral("mediaType"), QStringLiteral("Buch")},
                    {QStringLiteral("versionCount"), media.version + 3}, // misleading, as on the real server
                    {QStringLiteral("publisher"), QJsonObject{{QStringLiteral("publisherId"), 2},
                                                              {QStringLiteral("name"), QStringLiteral("Müller & Söhne")}}}});
            }
            return reply(socket, 200, found.isEmpty() ? QByteArray() : QJsonDocument(found).toJson());
        }
        const QString name = path.mid(7); // without /files/
        if (!files.contains(name))
            return reply(socket, 404, "<html>");
        static const QRegularExpression from(QStringLiteral("bytes=(\\d+)-"));
        const int start = from.match(QString::fromLatin1(header("Range"))).captured(1).toInt();
        const bool drop = drops.value(name) > 0;
        if (drop)
            --drops[name];
        reply(socket, start > 0 ? 206 : 200, files[name].mid(start), drop);
    }

    static void reply(QTcpSocket *socket, int status, const QByteArray &body, bool drop = false)
    {
        socket->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Length: " + QByteArray::number(body.size())
                      + "\r\nConnection: close\r\n\r\n" + (drop ? body.first(100'000) : body));
        socket->disconnectFromHost();
    }
};

// A pen with titles 8 and 9662 tapped but not downloaded
class FakePen
{
public:
    FakePen()
    {
        for (const char *name : {"book", "configure", "mp3"})
            QDir(m_folder.path()).mkpath(QStringLiteral("pen/") + QLatin1String(name));
        write(QStringLiteral("configure/settings.ini"),
              QByteArray("autooff=5\0\0\r\nfirmwareVersion=90\0\0\r\nImageVersion=92\0\0\r\n", 57) + QByteArray(99, '\0'));
        write(QStringLiteral("configure/tbd.txt"), records({8, 9662, 9662}));
    }

    QString root() const { return m_folder.filePath(QStringLiteral("pen")); }
    QString outside(const QString &name) const { return m_folder.filePath(name); }
    QString path(const QString &name) const { return root() + u'/' + name; }
    QByteArray read(const QString &name) const { return readBytes(path(name)); }
    void write(const QString &name, const QByteArray &data) const { put(path(name), data); }
    QStringList names(const QString &folder) const
    {
        return QDir(path(folder)).entryList(QDir::Files | QDir::Hidden, QDir::Name);
    }
    static void put(const QString &path, const QByteArray &data)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size())
            qFatal("Could not write %s", qPrintable(path));
    }

private:
    QTemporaryDir m_folder;
};
