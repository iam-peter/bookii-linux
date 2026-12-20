#include "backup.h"

#include <QDir>
#include <QDirIterator>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace {

const QString kIndex = u"backup.json"_s;
QString s_parent;

// Updates waiting to be installed must not come back with a backup. The rest
// is what computers leave on a drive.
bool belongsToPen(const QString &path)
{
    static const QRegularExpression other(
        u"^(configure/(firmwareV\\d+\\.bin|imageisoV\\d+\\.iso)|System Volume Information/.*|\\.Trash.*|"
        "\\.Spotlight.*|\\.fseventsd/.*|.*\\.part)$"_s,
        QRegularExpression::CaseInsensitiveOption);
    return !other.match(path).hasMatch();
}

bool isSetting(const QString &path) { return path.startsWith(u"configure/"_s, Qt::CaseInsensitive); }

void makeFolder(const QString &path)
{
    if (!QDir().mkpath(path))
        throw DiskError(u"Could not make the folder %1."_s.arg(path));
}

// One progress for many files
class Sum
{
public:
    Sum(const StepProgress &progress, const QString &name, qint64 total)
        : m_progress(progress ? progress(name) : Progress()), m_total(total) {}
    Progress next(qint64 size)
    {
        const qint64 before = m_done;
        m_done += size;
        return [this, before](qint64 done, qint64) { report(m_progress, before + done, m_total); };
    }

private:
    Progress m_progress;
    qint64 m_total;
    qint64 m_done = 0;
};

} // namespace

QString Backup::defaultParent()
{
    return !s_parent.isEmpty() ? s_parent
                               : QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + u"/BOOKii backups"_s;
}

void Backup::setDefaultParent(const QString &folder) { s_parent = folder; }

QString Backup::firmwareFile() const
{
    return m_folder + u"/firmwareV%1.bin"_s.arg(m_versions.firmware.value_or(0));
}

qint64 Backup::size() const
{
    qint64 sum = 0;
    for (const File &file : m_files)
        sum += file.size;
    return sum;
}

Backup Backup::make(const Pen &pen, const QString &parent, const StepProgress &progress, const CancelCheck &cancelled)
{
    Backup backup;
    const QDir root(pen.root());
    QDirIterator walk(pen.root(), QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (walk.hasNext()) {
        const QFileInfo file = walk.nextFileInfo();
        const QString path = root.relativeFilePath(file.filePath());
        if (belongsToPen(path))
            backup.m_files.insert(path, {file.size(), {}});
    }

    makeFolder(parent);
    const qint64 size = backup.size(), free = QStorageInfo(parent).bytesAvailable();
    if (size + 50'000'000 > free)
        throw BookiiError(u"Not enough room on this computer for a backup: %1 needed, %2 free."_s
                              .arg(humanSize(size), humanSize(free)));

    backup.m_made = QDateTime::currentDateTime();
    backup.m_versions = pen.systemVersions();
    const QString stem = QDir(parent).absoluteFilePath(backup.m_made.toString(u"yyyy-MM-dd HH.mm.ss"_s));
    QString target = stem;
    for (int i = 2; QFileInfo::exists(target); ++i)
        target = stem + u" (%1)"_s.arg(i);
    backup.m_folder = target + u".part"_s;
    try {
        Sum copying(progress, u"Backing up the pen"_s, size);
        for (auto it = backup.m_files.begin(); it != backup.m_files.end(); ++it) {
            const QString copy = backup.m_folder + u"/pen/"_s + it.key();
            makeFolder(QFileInfo(copy).path());
            it->hash = copyFile(root.filePath(it.key()), copy, copying.next(it->size), cancelled);
        }
        Sum checking(progress, u"Checking the backup"_s, size);
        for (auto it = backup.m_files.cbegin(); it != backup.m_files.cend(); ++it) {
            if (hashOfFile(backup.m_folder + u"/pen/"_s + it.key(), checking.next(it->size), cancelled) != it->hash)
                throw DiskError(u"The copy of %1 is damaged. No backup was made."_s.arg(it.key()));
        }
        makeFolder(backup.m_folder); // an empty pen has made none yet
        if (backup.m_versions.firmware) {
            const QString file = backup.firmwareFile();
            const QString name = QFileInfo(file).fileName();
            try {
                Server::download(Server::softwareUrl(name), file,
                                 progress ? progress(u"Downloading "_s + name) : Progress(), cancelled);
                Server::checkFirmware(file);
                backup.m_firmwareHash = hashOfFile(file);
            } catch (const DiskError &) {
                throw;
            } catch (const Cancelled &) {
                throw;
            } catch (const BookiiError &error) {
                removeFile(file);
                backup.m_firmwareProblem = error.text();
            }
        } else {
            backup.m_firmwareProblem = u"The pen does not say which firmware it has."_s;
        }
        backup.save();
        renameFile(backup.m_folder, target);
    } catch (...) {
        QDir(backup.m_folder).removeRecursively();
        throw;
    }
    backup.m_folder = target;
    return backup;
}

void Backup::save() const
{
    QJsonObject files;
    for (auto it = m_files.cbegin(); it != m_files.cend(); ++it)
        files.insert(it.key(), QJsonObject{{u"size"_s, it->size}, {u"sha256"_s, QString::fromLatin1(it->hash)}});
    QJsonObject index{{u"format"_s, 1}, {u"made"_s, m_made.toString(Qt::ISODate)}, {u"files"_s, files}};
    if (m_versions.firmware)
        index.insert(u"firmware"_s, *m_versions.firmware);
    if (m_versions.image)
        index.insert(u"image"_s, *m_versions.image);
    if (hasFirmware())
        index.insert(u"firmwareSha256"_s, QString::fromLatin1(m_firmwareHash));
    else
        index.insert(u"firmwareProblem"_s, m_firmwareProblem);
    replaceBytes(m_folder + u'/' + kIndex, QJsonDocument(index).toJson());
}

Backup::Backup(const QString &folder)
    : m_folder(QDir(folder).absolutePath())
{
    const QJsonObject index = QJsonDocument::fromJson(readBytes(m_folder + u'/' + kIndex)).object();
    if (index.value(u"format"_s).toInt() != 1)
        throw BookiiError(u"%1 is not a complete backup of a pen."_s.arg(folder));
    const auto version = [&index](const QString &key) {
        return index.contains(key) ? std::optional(index.value(key).toInt()) : std::nullopt;
    };
    m_made = QDateTime::fromString(index.value(u"made"_s).toString(), Qt::ISODate);
    m_versions = {version(u"firmware"_s), version(u"image"_s)};
    m_firmwareHash = index.value(u"firmwareSha256"_s).toString().toLatin1();
    m_firmwareProblem = index.value(u"firmwareProblem"_s).toString();
    const QJsonObject files = index.value(u"files"_s).toObject();
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (QDir::isAbsolutePath(it.key()) || it.key().split(u'/').contains(u".."_s))
            throw BookiiError(u"The backup %1 is damaged."_s.arg(folder));
        const QJsonObject file = it->toObject();
        m_files.insert(it.key(), {file.value(u"size"_s).toInteger(), file.value(u"sha256"_s).toString().toLatin1()});
    }
}

QList<Backup> Backup::all(const QString &parent)
{
    QList<Backup> backups;
    for (const QFileInfo &entry : QDir(parent).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (entry.fileName().endsWith(u".part"_s))
            continue;
        try {
            backups.append(Backup(entry.filePath()));
        } catch (const BookiiError &) {
            // Some other folder
        }
    }
    std::sort(backups.begin(), backups.end(), [](const Backup &a, const Backup &b) {
        return std::pair(a.m_made, a.m_folder) > std::pair(b.m_made, b.m_folder);
    });
    return backups;
}

int Backup::restore(const Pen &pen, const StepProgress &progress, const CancelCheck &cancelled) const
{
    const auto onPen = [&pen](const QString &path) { return pen.root() + u'/' + path; };
    QStringList wanted;
    qint64 size = 0, replaced = 0, largest = 0;
    Sum comparing(progress, u"Comparing the pen with the backup"_s, this->size());
    for (auto it = m_files.cbegin(); it != m_files.cend(); ++it) {
        const QFileInfo now(onPen(it.key()));
        const Progress step = comparing.next(it->size);
        if (now.exists()) {
            if (isSetting(it.key()) || (now.size() == it->size && hashOfFile(now.filePath(), step, cancelled) == it->hash))
                continue;
            replaced += now.size();
            largest = std::max(largest, now.size());
        }
        wanted.append(it.key());
        size += it->size;
    }
    // An old file goes only when the new one is complete
    const qint64 needed = size - replaced + largest, free = pen.space().free;
    if (needed > free)
        throw BookiiError(u"Not enough room on the pen: %1 needed, %2 free."_s.arg(humanSize(needed), humanSize(free)));

    // The whole backup must be fine before the first file on the pen changes
    Sum checking(progress, u"Checking the backup"_s, size);
    for (const QString &path : std::as_const(wanted)) {
        if (hashOfFile(m_folder + u"/pen/"_s + path, checking.next(m_files[path].size), cancelled) != m_files[path].hash)
            throw BookiiError(u"%1 is damaged in the backup. Nothing was changed on the pen."_s.arg(path));
    }
    Sum copying(progress, u"Copying to the pen"_s, size);
    for (const QString &path : std::as_const(wanted)) {
        makeFolder(QFileInfo(onPen(path)).path());
        copyFile(m_folder + u"/pen/"_s + path, onPen(path), copying.next(m_files[path].size), cancelled);
        if (hashOfFile(onPen(path)) != m_files[path].hash)
            throw DiskError(u"%1 did not arrive intact on the pen."_s.arg(path));
    }
    return int(wanted.size());
}

void Backup::stageFirmware(Pen &pen, const StepProgress &progress, const CancelCheck &cancelled) const
{
    if (!hasFirmware())
        throw BookiiError(u"There is no firmware in this backup. "_s + m_firmwareProblem);
    if (hashOfFile(firmwareFile()) != m_firmwareHash)
        throw BookiiError(u"The firmware in the backup is damaged. Nothing was changed on the pen."_s);
    pen.stageFirmwareFile(firmwareFile(), progress, cancelled);
}
