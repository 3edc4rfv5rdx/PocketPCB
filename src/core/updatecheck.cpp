#include "updatecheck.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include <algorithm>

namespace ppcb {

const char UPDATE_APP_KEY[] = "pocketpcb";

namespace {

// The account and the repository the releases are published in.
const char RELEASES[] = "https://github.com/3edc4rfv5rdx/PocketPCB/releases/latest";
const qint64 MS_PER_HOUR = 3600 * 1000;

} // namespace

QUrl updateManifestUrl()
{
    return QUrl(QLatin1String(RELEASES) + QStringLiteral("/download/latest.json"));
}

QUrl latestReleaseUrl()
{
    return QUrl(QLatin1String(RELEASES));
}

std::optional<UpdateInfo> parseUpdateManifest(const QByteArray &json, const QUrl &manifestUrl)
{
    const QJsonDocument document = QJsonDocument::fromJson(json);
    if (!document.isObject())
        return std::nullopt;
    const QJsonObject object = document.object();
    // A manifest of another program means a wrong address: it is no update.
    if (object.value(QStringLiteral("app")).toString() != QLatin1String(UPDATE_APP_KEY))
        return std::nullopt;
    UpdateInfo info;
    info.version = object.value(QStringLiteral("version")).toString();
    const QString url = object.value(QStringLiteral("url")).toString();
    info.sha256 = object.value(QStringLiteral("sha256")).toString().toLower().toLatin1();
    info.size = qint64(object.value(QStringLiteral("size")).toDouble());
    if (info.version.isEmpty() || url.isEmpty() || info.sha256.size() != 64)
        return std::nullopt;
    info.url = manifestUrl.resolved(QUrl(url));
    if (info.url.scheme() != QLatin1String("https") && info.url.scheme() != QLatin1String("http"))
        return std::nullopt;
    return info;
}

UpdateAnswer updateAnswer(bool answered, bool ok, const QByteArray &body, const QUrl &manifestUrl)
{
    UpdateAnswer answer;
    if (!answered)
        return answer;
    answer.info = ok ? parseUpdateManifest(body, manifestUrl) : std::nullopt;
    answer.status = answer.info ? UpdateAnswer::Status::Found : UpdateAnswer::Status::NoManifest;
    return answer;
}

bool isUpdateFile(const QString &path, const UpdateInfo &info)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    if (info.size > 0 && file.size() != info.size)
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&file) && hash.result().toHex() == info.sha256;
}

int compareVersions(const QString &a, const QString &b)
{
    const QStringList left = a.split(QLatin1Char('.'));
    const QStringList right = b.split(QLatin1Char('.'));
    for (int i = 0; i < std::max(left.size(), right.size()); ++i) {
        const qlonglong x = i < left.size() ? left.at(i).toLongLong() : 0;
        const qlonglong y = i < right.size() ? right.at(i).toLongLong() : 0;
        if (x != y)
            return x < y ? -1 : 1;
    }
    return 0;
}

qint64 offerHeldFor(const UpdateOffers &offers, qint64 now)
{
    const qint64 hold = UPDATE_OFFER_INTERVAL_HOURS * MS_PER_HOUR;
    const qint64 age = now - offers.lastOfferedAt;
    return age >= 0 && age < hold ? hold - age : 0;
}

bool updateDue(const UpdateInfo &info, const QString &current, const UpdateOffers &offers,
               qint64 now)
{
    if (compareVersions(info.version, current) <= 0)
        return false;
    if (info.version == offers.declined)
        return false;
    if (info.version == offers.lastOffered && offerHeldFor(offers, now) > 0)
        return false;
    return true;
}

} // namespace ppcb
