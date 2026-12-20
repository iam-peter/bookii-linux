#pragma once

#include <QByteArray>
#include <QString>

#include <functional>
#include <optional>

// A problem worth showing to the user as it is.
class BookiiError
{
public:
    explicit BookiiError(QString text) : m_text(std::move(text)) {}
    virtual ~BookiiError() = default;
    QString text() const { return m_text; }

private:
    QString m_text;
};

class Cancelled : public BookiiError
{
public:
    Cancelled();
};

// Reading or writing a file failed: trying the next title is pointless.
class DiskError : public BookiiError
{
public:
    using BookiiError::BookiiError;
};

// How far a file is; total is -1 while it is not known.
using Progress = std::function<void(qint64 done, qint64 total)>;
// Asked again and again during long work, from its thread.
using CancelCheck = std::function<bool()>;
// Starts a step with a name of its own.
using StepProgress = std::function<Progress(const QString &name)>;

inline bool isCancelled(const CancelCheck &check) { return check && check(); }
inline void report(const Progress &progress, qint64 done, qint64 total)
{
    if (progress)
        progress(done, total);
}

// 544.1 MB
QString humanSize(qint64 size);
// The first number in a text
std::optional<int> firstNumber(const QString &text);
// 00862
QString titleNumber(int mid);

// --- files on the pen -------------------------------------------------------

// folder/name, matching an existing entry whatever its upper or lower case
QString childPath(const QString &folder, const QString &name);
// UTF-8 text, empty if there is no such file
QString readText(const QString &path);
QByteArray readBytes(const QString &path);
// A name FAT accepts
QString safeName(const QString &name);

// These leave the target either complete or untouched.
void replaceBytes(const QString &path, const QByteArray &data);
// Returns the SHA-256 of what was copied, in hex.
QByteArray copyFile(const QString &source, const QString &target, const Progress &progress = {},
                    const CancelCheck &cancelled = {});
// The SHA-256 of a file as it is on the disk, not in the memory cache
QByteArray hashOfFile(const QString &path, const Progress &progress = {}, const CancelCheck &cancelled = {});
// Over an existing file, too
void renameFile(const QString &from, const QString &to);
void removeFile(const QString &path);
// Everything the system still holds back goes to the disk now
void flushFile(class QFile &file);
// Compares two files as they are on the disk, not in the memory cache
bool sameContent(const QString &one, const QString &other);

// Removes a half-written file, whatever happens
class PartFile
{
public:
    explicit PartFile(const QString &target) : path(target + QStringLiteral(".part")) {}
    ~PartFile();
    PartFile(const PartFile &) = delete;
    PartFile &operator=(const PartFile &) = delete;

    const QString path;
};
