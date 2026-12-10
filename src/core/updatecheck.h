#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

#include <optional>

namespace ppcb {

// Updates come from the newest GitHub release of the program: GitHub serves
// its assets under a path that never changes, so the program knows one
// address and never a version or a tag. The release carries the AppImage and
// latest.json, which 22-RelUpload.sh writes:
//
//   {"app": "pocketpcb", "version": "0.19.452",
//    "url": "pocketpcb-0.19.452-x86_64.AppImage",
//    "size": 31332856, "sha256": "<lowercase hex>"}
//
// "url" is read beside the manifest unless it is a whole http(s) address.
extern const char UPDATE_APP_KEY[];
// The manifest, and the page of the newest release.
QUrl updateManifestUrl();
QUrl latestReleaseUrl();

// A build the manifest offers.
struct UpdateInfo
{
    QString version;
    QUrl url;
    // 0 when not given.
    qint64 size = 0;
    // Lowercase hex.
    QByteArray sha256;
};

// The build 'json' offers, read at 'manifestUrl'; none for a manifest that
// is not one, or one of another program.
std::optional<UpdateInfo> parseUpdateManifest(const QByteArray &json, const QUrl &manifestUrl);

// What a check found.
struct UpdateAnswer
{
    enum class Status {
        // The server never answered.
        Unreachable,
        // It answered without a manifest of this program: the newest
        // release has none yet, or the answer is not one.
        NoManifest,
        Found,
    };
    Status status = Status::Unreachable;
    // Set when Found.
    std::optional<UpdateInfo> info;
};

// The answer to a check: 'answered' when the server gave an HTTP status,
// 'ok' when that status was a success, 'body' what it sent.
UpdateAnswer updateAnswer(bool answered, bool ok, const QByteArray &body, const QUrl &manifestUrl);

// Whether the file at 'path', as it lies on disk, is the build 'info'
// names: its SHA-256, and its size when the manifest gives one. False for a
// file that cannot be read.
bool isUpdateFile(const QString &path, const UpdateInfo &info);

// Negative, zero or positive as version 'a' ("0.19.452") is older than,
// the same as or newer than 'b', number by number; a missing number is 0.
int compareVersions(const QString &a, const QString &b);

// What the start-up check remembers of the offers the user answered.
struct UpdateOffers
{
    // The build put aside with Cancel: not offered again.
    QString declined;
    // The build last shown and answered, and when, in milliseconds since
    // the epoch.
    QString lastOffered;
    qint64 lastOfferedAt = 0;
};

// How long a build answered with Later is not put up again.
constexpr int UPDATE_OFFER_INTERVAL_HOURS = 6;

// How long from 'now' a build last offered at 'offers.lastOfferedAt' is
// still held back, in milliseconds; 0 once it may be offered again, and
// for a clock moved back.
qint64 offerHeldFor(const UpdateOffers &offers, qint64 now);

// Whether the start-up check offers 'info' to a program of version
// 'current' at 'now' (ms since the epoch): it is newer, not put aside, and
// not shown within UPDATE_OFFER_INTERVAL_HOURS. A clock moved back makes
// the last offer unusable, and the offer goes ahead.
bool updateDue(const UpdateInfo &info, const QString &current, const UpdateOffers &offers,
               qint64 now);

} // namespace ppcb
