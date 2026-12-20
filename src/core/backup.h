#pragma once

#include "pen.h"

#include <QDateTime>
#include <QMap>

// Copies of everything on a pen, each in a folder of its own on the computer:
//
//   pen/              the files of the pen
//   firmwareV62.bin   the maker's file of the firmware the pen had
//   backup.json       the checksum of every file; written last
//
// The firmware chip inside the pen cannot be read whole over USB. The maker's file
// of the same version is the nearest thing, if the server still has it.
// Throws BookiiError.
class Backup
{
public:
    // Where backups go if nothing else is said
    static QString defaultParent();
    static void setDefaultParent(const QString &folder); // for the tests

    // Copies the pen and compares the copy. No half backup is left behind.
    static Backup make(const Pen &pen, const QString &parent, const StepProgress &progress = {},
                       const CancelCheck &cancelled = {});
    // The complete ones, newest first
    static QList<Backup> all(const QString &parent);
    explicit Backup(const QString &folder);

    QString folder() const { return m_folder; }
    QDateTime made() const { return m_made; }
    SystemVersions versions() const { return m_versions; }
    qsizetype fileCount() const { return m_files.size(); }
    qint64 size() const;
    // Whether the firmware is in it, and if not, why
    bool hasFirmware() const { return !m_firmwareHash.isEmpty(); }
    QString firmwareProblem() const { return m_firmwareProblem; }

    // Puts back what is missing on the pen or differs, and returns how many
    // files that were. What came to the pen later stays, and so do the pen's
    // own settings and lists, unless they are missing.
    int restore(const Pen &pen, const StepProgress &progress = {}, const CancelCheck &cancelled = {}) const;
    // Puts the old firmware on the pen as an update
    void stageFirmware(Pen &pen, const StepProgress &progress = {}, const CancelCheck &cancelled = {}) const;

private:
    struct File
    {
        qint64 size = 0;
        QByteArray hash;
    };
    Backup() = default;
    QString firmwareFile() const;
    void save() const;

    QString m_folder;
    QDateTime m_made;
    SystemVersions m_versions;
    QByteArray m_firmwareHash;
    QString m_firmwareProblem;
    QMap<QString, File> m_files; // by path on the pen
};
