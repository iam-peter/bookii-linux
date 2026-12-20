#pragma once

#include "core/pen.h"
#include "rowmodel.h"

#include <QElapsedTimer>
#include <QObject>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QtQml/qqmlregistration.h>

#include <atomic>

class VideoLink;

// The pen as the window shows it, and everything the window does with it.
// Reading and writing happen in one background thread, one thing at a time;
// the results arrive as signals.
class PenManager : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    // --- the pen
    Q_PROPERTY(bool connected READ connected NOTIFY penChanged FINAL)
    Q_PROPERTY(QString root READ root NOTIFY penChanged FINAL)
    Q_PROPERTY(double used READ used NOTIFY penChanged FINAL)
    Q_PROPERTY(QString spaceText READ spaceText NOTIFY penChanged FINAL)
    // 0 for unknown or none
    Q_PROPERTY(int firmware READ firmware NOTIFY penChanged FINAL)
    Q_PROPERTY(int waitingFirmware READ waitingFirmware NOTIFY penChanged FINAL)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY penChanged FINAL)
    Q_PROPERTY(RowModel *titles READ titles CONSTANT FINAL)
    Q_PROPERTY(RowModel *music READ music CONSTANT FINAL)
    Q_PROPERTY(RowModel *recordings READ recordings CONSTANT FINAL)

    // --- the server
    Q_PROPERTY(RowModel *catalogue READ catalogue CONSTANT FINAL)

    // --- work going on
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged FINAL)
    Q_PROPERTY(QString step READ step NOTIFY progressChanged FINAL)
    Q_PROPERTY(QString progressText READ progressText NOTIFY progressChanged FINAL)
    // 0 to 1, or -1 while unknown
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged FINAL)

    // --- videos
    Q_PROPERTY(bool videosRunning READ videosRunning NOTIFY videosChanged FINAL)
    Q_PROPERTY(QString videoState READ videoState NOTIFY videosChanged FINAL)
    Q_PROPERTY(QStringList videos READ videos NOTIFY videosChanged FINAL)

public:
    explicit PenManager(QObject *parent = nullptr);
    ~PenManager() override;

    // A folder to use instead of looking for a pen (--pen)
    static void setFixedRoot(const QString &root);

    bool connected() const { return m_state.found; }
    QString root() const { return m_state.root; }
    double used() const;
    QString spaceText() const;
    int firmware() const { return m_state.firmware; }
    int waitingFirmware() const { return m_state.waitingFirmware; }
    int pendingCount() const { return m_state.pending; }
    RowModel *titles() { return &m_titles; }
    RowModel *music() { return &m_music; }
    RowModel *recordings() { return &m_recordings; }
    RowModel *catalogue() { return &m_catalogue; }
    bool busy() const { return m_busy; }
    QString step() const { return m_step; }
    QString progressText() const;
    double progress() const;
    bool videosRunning() const { return m_link != nullptr; }
    QString videoState() const { return m_videoState; }
    QStringList videos() const { return m_videos; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void cancel() { m_cancel = true; }
    Q_INVOKABLE void eject();

    // Asks the server; then syncPlanned() and, if the user agrees, startSync()
    Q_INVOKABLE void planSync();
    Q_INVOKABLE void startSync();
    Q_INVOKABLE void loadCatalogue();
    Q_INVOKABLE void installSelected();
    Q_INVOKABLE void removeSelected();

    // folder: "music" or "recordings"
    Q_INVOKABLE QStringList alreadyOnPen(const QString &folder, const QList<QUrl> &files) const;
    Q_INVOKABLE void addAudio(const QString &folder, const QList<QUrl> &files);
    Q_INVOKABLE QStringList alreadyIn(const QUrl &target, const QStringList &names) const;
    Q_INVOKABLE void saveAudio(const QString &folder, const QStringList &names, const QUrl &target);
    Q_INVOKABLE void deleteAudio(const QString &folder, const QStringList &names);

    // Asks the server; then firmwareChecked() and, if the user agrees,
    // startFirmware()
    Q_INVOKABLE void checkFirmware();
    // Makes a backup first. Without the old firmware in it this ends with
    // noWayBack(), unless `anyway`.
    Q_INVOKABLE void startFirmware(bool anyway = false);

    Q_INVOKABLE void makeBackup();
    // Newest first: folder, label, firmware, hasFirmware
    Q_INVOKABLE QVariantList backups() const;
    Q_INVOKABLE void restoreBackup(const QString &folder, bool firmware);

    // Reads the log; then usageRead() and, if the user agrees, sendUsage()
    Q_INVOKABLE void readUsage();
    Q_INVOKABLE void sendUsage();

    Q_INVOKABLE void connectVideos();
    Q_INVOKABLE void disconnectVideos();

signals:
    void penChanged();
    void busyChanged();
    void progressChanged();
    void videosChanged();

    void failed(const QString &title, const QString &text);
    // Something went well: a short word is enough
    void finished(const QString &text);
    void syncPlanned(const QStringList &jobs, const QString &note);
    void firmwareChecked(bool outdated, const QString &have, const QString &newest);
    void firmwareStaged(const QString &steps);
    void noWayBack(const QString &reason);
    void backupMade(const QString &folder, const QString &firmwareProblem);
    void usageRead(const QStringList &uses);
    void ejected();
    void videoFound(const QUrl &url);

private:
    struct State
    {
        bool found = false;
        QString root;
        Pen::Space space;
        int firmware = 0;
        int waitingFirmware = 0;
        int pending = 0;
        QList<QVariantMap> titles;
        QList<QVariantMap> music;
        QList<QVariantMap> recordings;
    };
    static State readState(bool mount);

    // What a task leaves to do in the window's thread when it is through
    using Finish = std::function<void()>;
    using Task = std::function<Finish()>;
    void work(const QString &step, const Task &task);
    // For tasks: how far they are, and whether the user wants them to stop
    StepProgress steps();
    CancelCheck cancelled() const;

    void scan(bool mount, bool force, const Finish &then = {});
    void setState(const State &state);
    void markInstalled();
    void install(const QList<Title> &titles);
    QString folderPath(const QString &folder) const;

    State m_state;
    RowModel m_titles, m_music, m_recordings, m_catalogue;
    TitleMap m_known; // the catalogue's titles by number
    QList<Title> m_planned;
    SystemVersions m_newest;

    QThreadPool m_thread;
    QTimer m_watch;
    bool m_scanning = false;
    bool m_busy = false;
    std::atomic_bool m_cancel = false;
    QString m_step;
    qint64 m_done = 0;
    qint64 m_total = -1;

    VideoLink *m_link = nullptr;
    QString m_videoState;
    QStringList m_videos;
};
