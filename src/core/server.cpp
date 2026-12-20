#include "server.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QTimer>
#include <QtEndian>

#include <exception>
#include <memory>

using namespace Qt::StringLiterals;

namespace {

QString s_api = u"https://www.bookii-medienservice.de/Medienserver-1.0/api/"_s;
QString s_files = u"https://www.bookii-streamingservice.de/files/"_s;
int s_retryDelay = 1000;
constexpr int kTries = 4;

QNetworkRequest requestFor(const QUrl &url, int timeout)
{
    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "bookii-linux/2.0");
    request.setTransferTimeout(timeout);
    return request;
}

void wait(qint64 milliseconds, const CancelCheck &cancelled)
{
    QEventLoop loop;
    QTimer end, poll;
    end.setSingleShot(true);
    QObject::connect(&end, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (isCancelled(cancelled))
            loop.quit();
    });
    end.start(int(milliseconds));
    poll.start(100);
    loop.exec();
    if (isCancelled(cancelled))
        throw Cancelled();
}

// Until the reply is finished; cancelling ends it
void waitFor(QNetworkReply *reply, const CancelCheck &cancelled)
{
    QEventLoop loop;
    QTimer poll;
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&poll, &QTimer::timeout, &loop, [&] {
        if (isCancelled(cancelled))
            reply->abort();
    });
    poll.start(100);
    if (!reply->isFinished())
        loop.exec();
    if (isCancelled(cancelled))
        throw Cancelled();
}

int statusOf(const QNetworkReply *reply)
{
    return reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
}

// The answer as JSON. Nothing found is an empty body, which gives null; a
// bare number is JSON as well, but nothing QJsonDocument reads.
QJsonValue getJson(const QString &path, const CancelCheck &cancelled)
{
    QNetworkAccessManager network;
    QString problem;
    for (int attempt = 0; attempt < kTries; ++attempt) {
        if (attempt > 0)
            wait(qint64(attempt) * s_retryDelay, cancelled);
        const std::unique_ptr<QNetworkReply> reply(
            network.get(requestFor(QUrl::fromEncoded((s_api + path).toUtf8()), 20'000)));
        waitFor(reply.get(), cancelled);
        if (reply->error() != QNetworkReply::NoError) {
            problem = reply->errorString();
            continue;
        }
        const QByteArray body = reply->readAll().trimmed();
        if (body.isEmpty())
            return QJsonValue::Null;
        bool isNumber = false;
        if (const int number = body.toInt(&isNumber); isNumber)
            return number;
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(body, &error);
        if (error.error == QJsonParseError::NoError)
            return document.isArray() ? QJsonValue(document.array()) : QJsonValue(document.object());
        problem = error.errorString();
    }
    throw BookiiError(u"The BOOKii server did not answer properly: %1"_s.arg(problem));
}

QString oneLine(const QJsonValue &value) { return value.toVariant().toString().simplified(); }

Title titleFrom(const QJsonObject &media, int version)
{
    static const QRegularExpression breaks(u"[\r\n]+"_s);
    const QJsonObject publisher = media.value("publisher"_L1).toObject();
    Title title;
    title.mid = media.value("mid"_L1).toVariant().toInt();
    title.name = oneLine(media.value("title"_L1));
    title.publisher = oneLine(publisher.value("name"_L1));
    title.author = oneLine(media.value("author"_L1));
    title.isbn = oneLine(media.value("isbn"_L1));
    title.kind = oneLine(media.value("mediaType"_L1));
    if (const QString area = oneLine(media.value("bookAreaCode"_L1)); !area.isEmpty())
        title.area = area;
    title.version = version;
    title.volume = media.value("volume"_L1).toVariant().toInt();
    // Kept exactly as it is, spaces included: the pen's files have them too
    title.coverUrl = media.value("coverUrl"_L1).toString().replace(breaks, u" "_s);
    if (const QJsonValue id = publisher.value("publisherId"_L1); !id.isUndefined() && !id.isNull())
        title.publisherId = id.toVariant().toInt();
    return title;
}

// The published version of every title. The "versionCount" of a title looks
// like the same thing, but also counts versions that were never published
// and cannot be downloaded.
QMap<int, int> fetchVersions(const CancelCheck &cancelled)
{
    QMap<int, int> versions;
    const QJsonObject all = getJson(u"download/versions/"_s, cancelled).toObject();
    for (auto it = all.begin(); it != all.end(); ++it) {
        if (const int mid = it.key().toInt(); mid > 0)
            versions.insert(mid, it.value().toVariant().toInt());
    }
    return versions;
}

TitleMap fetchDetails(QList<int> mids, const QMap<int, int> &versions, const CancelCheck &cancelled)
{
    std::sort(mids.begin(), mids.end());
    mids.erase(std::unique(mids.begin(), mids.end()), mids.end());
    TitleMap found;
    for (qsizetype start = 0; start < mids.size(); start += 60) {
        QStringList wanted;
        for (const int mid : mids.mid(start, 60))
            wanted.append(u'"' + titleNumber(mid) + u'"'); // the quotes are required
        const QString query = QString::fromLatin1(QUrl::toPercentEncoding(wanted.join(u',')));
        const QJsonArray medias = getJson(u"download/medias?mids="_s + query, cancelled).toArray();
        for (const QJsonValue &media : medias) {
            const int mid = media.toObject().value("mid"_L1).toVariant().toInt();
            if (mid > 0)
                found.insert(mid, titleFrom(media.toObject(), versions.value(mid, 1)));
        }
    }
    return found;
}

QByteArray headOf(const QString &path, qint64 from, qint64 size)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(from))
        return {};
    return file.read(size);
}

} // namespace

void Server::setBase(const QString &api, const QString &files)
{
    s_api = api;
    s_files = files;
}

void Server::setRetryDelay(int milliseconds) { s_retryDelay = milliseconds; }

TitleMap Server::fetchTitles(const QList<int> &mids, const CancelCheck &cancelled)
{
    return mids.isEmpty() ? TitleMap() : fetchDetails(mids, fetchVersions(cancelled), cancelled);
}

TitleMap Server::fetchCatalogue(const CancelCheck &cancelled)
{
    const QMap<int, int> versions = fetchVersions(cancelled);
    return fetchDetails(versions.keys(), versions, cancelled);
}

SystemVersions Server::fetchSystemVersions(const CancelCheck &cancelled)
{
    const int firmware = getJson(u"software/firmware/version/"_s, cancelled).toInt();
    const int image = getJson(u"software/imageiso/version/"_s, cancelled).toInt();
    if (firmware <= 0 || image <= 0)
        throw BookiiError(u"The BOOKii server did not say which firmware is the newest."_s);
    return {firmware, image};
}

void Server::sendReport(const QStringList &numbers)
{
    QNetworkAccessManager network;
    QNetworkRequest request = requestFor(QUrl(s_api + u"penStatistics/123"_s), 30'000);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const std::unique_ptr<QNetworkReply> reply(
        network.post(request, QJsonDocument(QJsonArray::fromStringList(numbers)).toJson(QJsonDocument::Compact)));
    waitFor(reply.get(), {});
    if (reply->error() == QNetworkReply::NoError && statusOf(reply.get()) == 200)
        return;
    // Not repeated by itself: it may have arrived, and would then count twice
    throw BookiiError(u"The usage report was not confirmed: %1"_s.arg(
        reply->error() != QNetworkReply::NoError ? reply->errorString()
                                                 : u"HTTP %1"_s.arg(statusOf(reply.get()))));
}

QUrl Server::audioUrl(const Title &title)
{
    return QUrl(s_files + u"%1/%2/%3/%4_en.kii"_s.arg(title.publisherId.value_or(0)).arg(title.mid)
                              .arg(title.version.value_or(1)).arg(titleNumber(title.mid)));
}

QUrl Server::coverUrl(const Title &title)
{
    return QUrl(s_files + u"%1/%2/%2_en.png"_s.arg(title.publisherId.value_or(0)).arg(title.mid));
}

QUrl Server::softwareUrl(const QString &fileName) { return QUrl(s_files + u"software/"_s + fileName); }

void Server::download(const QUrl &url, const QString &target, const Progress &progress,
                      const CancelCheck &cancelled, const std::function<void(qint64)> &beforeWrite)
{
    QFile out(target);
    const auto writeFailed = [&out, &target] {
        return DiskError(u"Could not write %1: %2"_s.arg(target.section(u'/', -1), out.errorString()));
    };
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        throw writeFailed();

    QNetworkAccessManager network;
    qint64 done = 0, total = -1;
    for (int attempt = 0; attempt < kTries; ++attempt) {
        if (attempt > 0)
            wait(qint64(s_retryDelay) << attempt, cancelled);
        QNetworkRequest request = requestFor(url, 30'000);
        // As it is: a file packed on the way has no length to check against
        request.setRawHeader("Accept-Encoding", "identity");
        if (done > 0)
            request.setRawHeader("Range", "bytes=" + QByteArray::number(done) + '-');
        const std::unique_ptr<QNetworkReply> reply(network.get(request));
        // The pen writes far slower than the line delivers
        reply->setReadBufferSize(4 * 1024 * 1024);

        bool started = false;
        std::exception_ptr problem;
        // No exception may pass through Qt's event loop
        const auto take = [&] {
            if (problem)
                return;
            try {
                const int status = statusOf(reply.get());
                if (status != 200 && status != 206)
                    return;
                if (!started) {
                    started = true;
                    if (done > 0 && status != 206) {
                        done = 0;
                        if (!out.seek(0) || !out.resize(0))
                            throw writeFailed();
                    }
                    const QVariant length = reply->header(QNetworkRequest::ContentLengthHeader);
                    if (length.isValid()) {
                        total = done + length.toLongLong();
                        if (beforeWrite)
                            beforeWrite(total - done);
                    }
                }
                while (reply->bytesAvailable() > 0) {
                    if (isCancelled(cancelled))
                        throw Cancelled();
                    const QByteArray block = reply->read(256 * 1024);
                    if (block.isEmpty())
                        break;
                    if (out.write(block) != block.size())
                        throw writeFailed();
                    done += block.size();
                    report(progress, done, total);
                }
            } catch (...) {
                problem = std::current_exception();
                reply->abort();
            }
        };
        QObject::connect(reply.get(), &QNetworkReply::readyRead, reply.get(), take);
        waitFor(reply.get(), cancelled);
        take(); // what came with the end
        if (problem)
            std::rethrow_exception(problem);

        const int status = statusOf(reply.get());
        if (status >= 400 && status < 500)
            throw BookiiError(u"The server does not have this file (HTTP %1)."_s.arg(status));
        const bool complete = total >= 0 ? done == total : reply->error() == QNetworkReply::NoError;
        if (started && complete) {
            flushFile(out);
            return;
        }
        // Trouble with the network: on from here
    }
    throw BookiiError(u"The download kept breaking off. Please try again later."_s);
}

// Starts with big-endian numbers: table offset, 2, first code, last code,
// number of codes, title number. The title number is no use for checking:
// reissued titles keep the one they had before.
void Server::checkAudio(const QString &path)
{
    const QByteArray head = headOf(path, 0, 24);
    if (head.size() == 24) {
        const auto number = [&head](int i) { return qFromBigEndian<quint32>(head.constData() + 4 * i); };
        if (number(1) == 2 && number(4) == number(3) - number(2) + 1)
            return;
    }
    throw BookiiError(u"The server sent something that is not a BOOKii audio file."_s);
}

// The USB name in UTF-16 at the start, then at 0x100 the chip's name, the
// number of program modules and a table of them, each with the sum of its
// 16-bit words. Addresses count words from 0x400000. The layout comes from
// the Albituzka project (pens with the same chip).
void Server::checkFirmware(const QString &path)
{
    const BookiiError bad(u"The server sent something that is not firmware for this pen."_s);
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        throw bad;
    const QByteArray data = file.readAll();
    const QString model = u"SN95300"_s;
    const QByteArray utf16(reinterpret_cast<const char *>(model.utf16()), model.size() * 2);
    if (data.size() < 0x200 || !data.first(64).contains(utf16))
        throw bad;
    const auto word = [&data](qsizetype at) { return qFromLittleEndian<quint16>(data.constData() + at); };
    const auto number = [&data](qsizetype at) { return qFromLittleEndian<quint32>(data.constData() + at); };
    const int modules = word(0x108);
    if (modules < 1 || modules > 14) // as many as fit below 0x200
        throw bad;
    for (int i = 0; i < modules; ++i) {
        const qsizetype entry = 0x10a + 16 * i;
        const qint64 words = word(entry + 2);
        const qint64 start = (qint64(number(entry + 4)) - 0x400000) * 2;
        if (start < 0 || words == 0 || start + 2 * words > data.size())
            throw bad;
        quint32 sum = 0;
        for (qint64 w = 0; w < words; ++w)
            sum += word(start + 2 * w);
        if (sum != number(entry + 12))
            throw BookiiError(u"The firmware from the server is damaged: a checksum inside it is wrong."_s);
    }
}

// A CD image with the BOOKii programs
void Server::checkImage(const QString &path)
{
    const QByteArray head = headOf(path, 16 * 2048, 72);
    if (head.mid(1, 5) != "CD001" || !head.mid(40).startsWith("BOOKII"))
        throw BookiiError(u"The server sent something that is not a BOOKii image."_s);
}
