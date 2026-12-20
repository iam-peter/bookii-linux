#pragma once

#include "server.h"

#include <QFileInfo>

// The content of a pen: a folder with book/, configure/, mp3/ and
// diyrecord/. Everything works with plain files, so a copy of a pen will do
// for tests. Throws BookiiError.
class Pen
{
public:
    explicit Pen(const QString &root);
    virtual ~Pen() = default;

    static bool looksLikeOne(const QString &root);

    QString root() const { return m_root; }
    QString musicFolder() const { return m_music; }
    QString recordingsFolder() const { return m_recordings; }

    struct Space
    {
        qint64 free = 0;
        qint64 total = 0;
    };
    virtual Space space() const; // tests make a pen full

    // --- firmware
    SystemVersions systemVersions() const;
    // What of `newest` the pen does not have yet
    SystemVersions outdated(const SystemVersions &newest) const;
    // The firmware version the pen will install when switched on
    std::optional<int> waitingFirmware() const;
    // Puts what is outdated on the pen, which installs it when next switched
    // on. Downloaded to the computer and checked first, and compared again
    // once it is on the pen.
    void stageFirmware(const SystemVersions &newest, const StepProgress &progress = {},
                       const CancelCheck &cancelled = {});
    // The same with a file called firmwareV<n>.bin, which may be older than
    // the firmware the pen has. It is not known whether the pen takes it.
    void stageFirmwareFile(const QString &path, const StepProgress &progress = {}, const CancelCheck &cancelled = {});

    // --- usage log
    // Title numbers, one per use, as the pen wrote them
    QStringList usage() const;
    struct Use
    {
        QString title;
        int count = 0;
    };
    QList<Use> usageSummary() const;
    // Sends the log to the maker and empties it, like the official program
    void sendUsage();

    // --- titles
    QList<Title> titles() const;
    QString coverFile(int mid) const;
    // Titles tapped with the pen that still have to be downloaded
    QList<int> pending() const;
    // Downloads a title onto the pen, replacing an older version
    void install(const Title &title, const Progress &progress = {}, const CancelCheck &cancelled = {});
    void remove(int mid);

    // --- own audio: folder is musicFolder() or recordingsFolder()
    QFileInfoList audio(const QString &folder) const;
    QString findAudio(const QString &folder, const QString &name) const;
    QString addAudio(const QString &folder, const QString &source, bool replace,
                     const Progress &progress = {}, const CancelCheck &cancelled = {});
    static bool isAudio(const QString &fileName);

private:
    // Paths of a title's files by ending (kii, txt, png)
    using TitleFiles = QMap<QString, QString>;
    QMap<int, TitleFiles> titleFiles() const;
    QFileInfoList updateFiles(const QString &ending) const;
    void putUpdates(const QStringList &files, const StepProgress &progress, const CancelCheck &cancelled);
    void needSpace(qint64 size) const;
    void dropPending(int mid);

    QString m_root;
    QString m_book;
    QString m_configure;
    QString m_music;
    QString m_recordings;
};

// One title to download, and why
struct Job
{
    Title title;
    QString reason;
};

struct SyncPlan
{
    QList<Job> jobs;
    QList<int> unknown; // waiting on the pen, but not known to the server
};

// What has to be downloaded. Only looks; nothing on the pen changes.
SyncPlan planSync(const Pen &pen, const CancelCheck &cancelled = {});

// From the official updater, except for the battery
QString updateSteps();
