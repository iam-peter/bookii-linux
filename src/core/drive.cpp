#include "drive.h"

#include "common.h"
#include "pen.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <unistd.h>

using namespace Qt::StringLiterals;

namespace {

bool isPenFileSystem(const QString &name)
{
    return name == u"vfat" || name == u"msdos" || name == u"exfat" || name == u"fuseblk";
}

struct Mount
{
    QString device;
    QString path;
    QString fileSystem;
};

// Spaces and the like are written as \040 in /proc/self/mounts
QString unescaped(const QByteArray &text)
{
    QByteArray result;
    for (qsizetype i = 0; i < text.size(); ++i) {
        bool ok = false;
        const int code = text[i] == '\\' ? text.mid(i + 1, 3).toInt(&ok, 8) : 0;
        result += ok ? char(code) : text[i];
        if (ok)
            i += 3;
    }
    return QFile::decodeName(result);
}

QList<Mount> mounts()
{
    QList<Mount> all;
    QFile file(u"/proc/self/mounts"_s);
    if (!file.open(QIODevice::ReadOnly))
        return all;
    for (const QByteArray &line : file.readAll().split('\n')) {
        const QList<QByteArray> fields = line.split(' ');
        if (fields.size() >= 3)
            all.append({unescaped(fields[0]), unescaped(fields[1]), QString::fromLatin1(fields[2])});
    }
    return all;
}

QByteArray run(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.start(program, arguments);
    if (!process.waitForStarted())
        throw BookiiError(u"%1 is not installed."_s.arg(program));
    process.closeWriteChannel();
    process.waitForFinished(-1);
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        const QString error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        throw BookiiError(error.isEmpty() ? u"%1 failed."_s.arg(program) : error);
    }
    return process.readAllStandardOutput();
}

QByteArray lsblk()
{
    return run(u"lsblk"_s, {u"-J"_s, u"-o"_s, u"PATH,LABEL,FSTYPE,MOUNTPOINT,TYPE,PKNAME,MODEL"_s});
}

// Every device, those in others too, with the model of the disk they are on
void collect(const QJsonArray &devices, const QString &model, QList<QJsonObject> &all)
{
    for (const QJsonValue &value : devices) {
        QJsonObject device = value.toObject();
        if (device.value("model"_L1).toString().isEmpty())
            device.insert("model"_L1, model);
        all.append(device);
        collect(device.value("children"_L1).toArray(), device.value("model"_L1).toString(), all);
    }
}

QList<QJsonObject> devicesIn(const QByteArray &json)
{
    QList<QJsonObject> all;
    collect(QJsonDocument::fromJson(json).object().value("blockdevices"_L1).toArray(), {}, all);
    return all;
}

} // namespace

QList<QString> Drive::unmountedPens(const QByteArray &json)
{
    QList<QString> pens;
    for (const QJsonObject &device : devicesIn(json)) {
        // Many pens have no label at all; the model is their USB chip
        const QString label = device.value("label"_L1).toString().toUpper();
        const bool isPen = label == u"BOOKII" || label == u"BOOKII_DATA"
                           || device.value("model"_L1).toString().contains(u"SN95300"_s);
        if (isPen && isPenFileSystem(device.value("fstype"_L1).toString())
            && device.value("mountpoint"_L1).toString().isEmpty())
            pens.append(device.value("path"_L1).toString());
    }
    return pens;
}

QString Drive::findMounted()
{
    for (const Mount &mount : mounts()) {
        if (isPenFileSystem(mount.fileSystem) && Pen::looksLikeOne(mount.path))
            return mount.path;
    }
    return {};
}

QString Drive::find()
{
    if (const QString root = findMounted(); !root.isEmpty())
        return root;
    const QList<QString> pens = unmountedPens(lsblk());
    if (pens.isEmpty())
        return {};
    run(u"udisksctl"_s, {u"mount"_s, u"--no-user-interaction"_s, u"-b"_s, pens.first()});
    return findMounted();
}

void Drive::eject(const QString &root)
{
    const QString path = QFileInfo(root).canonicalFilePath();
    QString device;
    for (const Mount &mount : mounts()) {
        if (mount.path == path && mount.device.startsWith(u"/dev/"_s))
            device = mount.device;
    }
    if (device.isEmpty())
        throw BookiiError(u"%1 is a folder, not a connected pen."_s.arg(root));
    QString disk = device;
    for (const QJsonObject &entry : devicesIn(lsblk())) {
        const QString parent = entry.value("pkname"_L1).toString();
        if (entry.value("path"_L1).toString() == device && !parent.isEmpty())
            disk = u"/dev/"_s + parent;
    }
    ::sync();
    run(u"udisksctl"_s, {u"unmount"_s, u"-b"_s, device});
    try {
        run(u"udisksctl"_s, {u"power-off"_s, u"-b"_s, disk});
    } catch (const BookiiError &) {
        // Unmounted, so it is safe to unplug; the pen also has a CD drive
    }
}
