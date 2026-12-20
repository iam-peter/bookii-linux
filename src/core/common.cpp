#include "common.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>

namespace {

constexpr qint64 kChunk = 256 * 1024;

[[noreturn]] void failed(const QString &what, const QString &path, const QString &why)
{
    throw DiskError(QStringLiteral("Could not %1 %2: %3").arg(what, QFileInfo(path).fileName(), why));
}

void open(QFile &file, QIODevice::OpenMode mode)
{
    if (!file.open(mode)) {
        failed(mode & QIODevice::WriteOnly ? QStringLiteral("write") : QStringLiteral("read"),
               file.fileName(), file.errorString());
    }
}

// The names in a folder are safe only once the folder itself is written
void flushFolderOf(const QString &path)
{
    const int fd = ::open(QFile::encodeName(QFileInfo(path).path()).constData(), O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
}

} // namespace

Cancelled::Cancelled() : BookiiError(QStringLiteral("Cancelled.")) {}

PartFile::~PartFile() { QFile::remove(path); }

QString humanSize(qint64 size)
{
    double value = double(size);
    for (const char *unit : {"B", "KB", "MB", "GB"}) {
        const bool small = unit[0] == 'B' || unit[0] == 'K';
        if (value < 1000 || unit[0] == 'G')
            return QStringLiteral("%1 %2").arg(value, 0, 'f', small ? 0 : 1).arg(QLatin1String(unit));
        value /= 1000;
    }
    Q_UNREACHABLE_RETURN({});
}

std::optional<int> firstNumber(const QString &text)
{
    static const QRegularExpression digits(QStringLiteral("[0-9]+"));
    bool ok = false;
    const int number = digits.match(text).captured().toInt(&ok);
    return ok ? std::optional(number) : std::nullopt;
}

QString titleNumber(int mid) { return QStringLiteral("%1").arg(mid, 5, 10, QLatin1Char('0')); }

QString childPath(const QString &folder, const QString &name)
{
    const QString exact = folder + u'/' + name;
    if (QFileInfo::exists(exact))
        return exact;
    const QStringList entries = QDir(folder).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
    for (const QString &entry : entries) {
        if (entry.compare(name, Qt::CaseInsensitive) == 0)
            return folder + u'/' + entry;
    }
    return exact;
}

QByteArray readBytes(const QString &path)
{
    if (!QFileInfo::exists(path))
        return {};
    QFile file(path);
    open(file, QIODevice::ReadOnly);
    const QByteArray data = file.readAll();
    if (file.error() != QFileDevice::NoError)
        failed(QStringLiteral("read"), path, file.errorString());
    return data;
}

QString readText(const QString &path)
{
    QByteArray data = readBytes(path);
    if (data.startsWith("\xef\xbb\xbf"))
        data.remove(0, 3);
    return QString::fromUtf8(data);
}

QString safeName(const QString &name)
{
    static const QRegularExpression bad(QStringLiteral(R"([\x00-\x1f<>:"/\\|?*])"));
    static const QRegularExpression end(QStringLiteral("[ .]+$"));
    QString safe = name;
    safe.replace(bad, QStringLiteral("_")).remove(end);
    return safe.isEmpty() ? QStringLiteral("_") : safe;
}

void flushFile(QFile &file)
{
    if (!file.flush())
        failed(QStringLiteral("write"), file.fileName(), file.errorString());
    if (::fsync(file.handle()) != 0)
        failed(QStringLiteral("write"), file.fileName(), QString::fromLocal8Bit(std::strerror(errno)));
}

void renameFile(const QString &from, const QString &to)
{
    // Not QFile::rename(), which refuses to replace a file
    if (std::rename(QFile::encodeName(from).constData(), QFile::encodeName(to).constData()) != 0)
        failed(QStringLiteral("write"), to, QString::fromLocal8Bit(std::strerror(errno)));
    flushFolderOf(to);
}

void removeFile(const QString &path)
{
    QFile file(path);
    if (file.exists() && !file.remove())
        failed(QStringLiteral("delete"), path, file.errorString());
}

void replaceBytes(const QString &path, const QByteArray &data)
{
    const PartFile part(path);
    QFile out(part.path);
    open(out, QIODevice::WriteOnly);
    if (out.write(data) != data.size())
        failed(QStringLiteral("write"), path, out.errorString());
    flushFile(out);
    out.close();
    renameFile(part.path, path);
}

QByteArray copyFile(const QString &source, const QString &target, const Progress &progress,
                    const CancelCheck &cancelled)
{
    QFile in(source);
    open(in, QIODevice::ReadOnly);
    const PartFile part(target);
    QFile out(part.path);
    open(out, QIODevice::WriteOnly);
    const qint64 total = in.size();
    qint64 done = 0;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (true) {
        if (isCancelled(cancelled))
            throw Cancelled();
        const QByteArray block = in.read(kChunk);
        if (in.error() != QFileDevice::NoError)
            failed(QStringLiteral("read"), source, in.errorString());
        if (block.isEmpty())
            break;
        if (out.write(block) != block.size())
            failed(QStringLiteral("write"), target, out.errorString());
        hash.addData(block);
        done += block.size();
        report(progress, done, total);
    }
    flushFile(out);
    out.close();
    renameFile(part.path, target);
    return hash.result().toHex();
}

QByteArray hashOfFile(const QString &path, const Progress &progress, const CancelCheck &cancelled)
{
    QFile file(path);
    open(file, QIODevice::ReadOnly | QIODevice::Unbuffered);
    ::posix_fadvise(file.handle(), 0, 0, POSIX_FADV_DONTNEED);
    const qint64 total = file.size();
    qint64 done = 0;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (true) {
        if (isCancelled(cancelled))
            throw Cancelled();
        const QByteArray block = file.read(kChunk);
        if (file.error() != QFileDevice::NoError)
            failed(QStringLiteral("read"), path, file.errorString());
        if (block.isEmpty())
            return hash.result().toHex();
        hash.addData(block);
        done += block.size();
        report(progress, done, total);
    }
}

bool sameContent(const QString &one, const QString &other)
{
    QFile first(one), second(other);
    for (QFile *file : {&first, &second}) {
        open(*file, QIODevice::ReadOnly | QIODevice::Unbuffered);
        ::posix_fadvise(file->handle(), 0, 0, POSIX_FADV_DONTNEED);
    }
    if (first.size() != second.size())
        return false;
    while (true) {
        const QByteArray block = first.read(kChunk);
        if (block != second.read(kChunk) || first.error() != QFileDevice::NoError
            || second.error() != QFileDevice::NoError)
            return false;
        if (block.isEmpty())
            return true;
    }
}
