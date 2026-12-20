#pragma once

#include "title.h"

#include <QUrl>

// Firmware and CD image versions, on the pen or on the server
struct SystemVersions
{
    std::optional<int> firmware;
    std::optional<int> image;
    bool operator==(const SystemVersions &) const = default;
};

// The BOOKii server, which needs no login. Every call waits for the answer
// (it runs an event loop of its own) and throws BookiiError.
namespace Server {

// Another server and shorter waits, for the tests
void setBase(const QString &api, const QString &files);
void setRetryDelay(int milliseconds);

// Titles by number. Unknown numbers are missing from the result.
TitleMap fetchTitles(const QList<int> &mids, const CancelCheck &cancelled = {});
// Every title the server offers
TitleMap fetchCatalogue(const CancelCheck &cancelled = {});
SystemVersions fetchSystemVersions(const CancelCheck &cancelled = {});
// Tells the maker which titles were used: one number per use, nothing else
void sendReport(const QStringList &numbers);

QUrl audioUrl(const Title &title);
QUrl coverUrl(const Title &title);
QUrl softwareUrl(const QString &fileName);

// Downloads to a file, going on where it left off if the line drops.
// beforeWrite gets the size still to come and may throw.
void download(const QUrl &url, const QString &target, const Progress &progress = {},
              const CancelCheck &cancelled = {}, const std::function<void(qint64)> &beforeWrite = {});

// Make sure a file is what it should be, not, say, an error page.
void checkAudio(const QString &path);
void checkFirmware(const QString &path);
void checkImage(const QString &path);

} // namespace Server
