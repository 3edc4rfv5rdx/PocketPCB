#include "updatecheck.h"

#include <QCryptographicHash>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

using namespace ppcb;

namespace {

const QByteArray SHA(64, 'a');

QByteArray manifest(const QString &app, const QString &version, const QString &url)
{
    return QStringLiteral("{\"app\": \"%1\", \"version\": \"%2\", \"url\": \"%3\", "
                          "\"size\": 1234, \"sha256\": \"%4\"}")
        .arg(app, version, url, QString::fromLatin1(SHA))
        .toUtf8();
}

UpdateInfo build(const QString &version)
{
    UpdateInfo info;
    info.version = version;
    return info;
}

} // namespace

class TestUpdateCheck : public QObject
{
    Q_OBJECT

private slots:
    void aManifestIsReadBesideItself()
    {
        const auto info = parseUpdateManifest(
            manifest(QStringLiteral("pocketpcb"), QStringLiteral("0.20.460"),
                     QStringLiteral("pocketpcb-0.20.460-x86_64.AppImage")),
            updateManifestUrl());
        QVERIFY(info.has_value());
        QCOMPARE(info->version, QStringLiteral("0.20.460"));
        QCOMPARE(info->size, qint64(1234));
        QCOMPARE(info->sha256, SHA);
        QCOMPARE(info->url.toString(),
                 QStringLiteral("https://github.com/3edc4rfv5rdx/PocketPCB/releases/latest/"
                                "download/pocketpcb-0.20.460-x86_64.AppImage"));
        // A whole address is taken as it is.
        const auto elsewhere = parseUpdateManifest(
            manifest(QStringLiteral("pocketpcb"), QStringLiteral("1.0.1"),
                     QStringLiteral("https://example.org/p.AppImage")),
            updateManifestUrl());
        QCOMPARE(elsewhere->url.toString(), QStringLiteral("https://example.org/p.AppImage"));
    }

    void otherManifestsAreNoUpdate()
    {
        QVERIFY(!parseUpdateManifest(manifest(QStringLiteral("steps"), QStringLiteral("1.0.1"),
                                              QStringLiteral("a.AppImage")),
                                     updateManifestUrl()));
        QVERIFY(!parseUpdateManifest(QByteArray("not json"), updateManifestUrl()));
        QVERIFY(!parseUpdateManifest(QByteArray("{\"app\": \"pocketpcb\", \"version\": \"1.0.1\", "
                                                "\"url\": \"a.AppImage\", \"sha256\": \"ab\"}"),
                                     updateManifestUrl()));
    }

    void aDownloadIsCheckedAsItLiesOnDisk()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QByteArray content("an AppImage of some build");
        UpdateInfo info;
        info.sha256 = QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex();
        info.size = content.size();
        const QString path = folder.filePath(QStringLiteral("p.AppImage"));
        const auto write = [&path](const QByteArray &bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
                   && file.write(bytes) == bytes.size();
        };
        QVERIFY(write(content));
        QVERIFY(isUpdateFile(path, info));
        // Written short, as on a full disk: the bytes that came still match
        // the manifest, the file does not.
        QVERIFY(write(content.left(content.size() - 1)));
        QVERIFY(!isUpdateFile(path, info));
        info.size = 0;
        QVERIFY(!isUpdateFile(path, info));
        // The right bytes under a wrong size.
        QVERIFY(write(content));
        info.size = content.size() + 1;
        QVERIFY(!isUpdateFile(path, info));
        // No file at all.
        info.size = 0;
        QVERIFY(!isUpdateFile(folder.filePath(QStringLiteral("none")), info));
    }

    void aCheckTellsUnreachableFromNoManifest()
    {
        const QByteArray good = manifest(QStringLiteral("pocketpcb"), QStringLiteral("1.0.1"),
                                         QStringLiteral("a.AppImage"));
        // No HTTP status: the network failed.
        QCOMPARE(updateAnswer(false, false, QByteArray(), updateManifestUrl()).status,
                 UpdateAnswer::Status::Unreachable);
        // Reached, but the newest release has no manifest yet (404).
        QCOMPARE(updateAnswer(true, false, QByteArray("Not Found"), updateManifestUrl()).status,
                 UpdateAnswer::Status::NoManifest);
        // Reached, and what came is no manifest of this program.
        QCOMPARE(updateAnswer(true, true, QByteArray("<html>"), updateManifestUrl()).status,
                 UpdateAnswer::Status::NoManifest);
        const UpdateAnswer found = updateAnswer(true, true, good, updateManifestUrl());
        QCOMPARE(found.status, UpdateAnswer::Status::Found);
        QCOMPARE(found.info->version, QStringLiteral("1.0.1"));
    }

    void versionsCompareNumberByNumber()
    {
        QVERIFY(compareVersions(QStringLiteral("0.19.452"), QStringLiteral("0.20.453")) < 0);
        QVERIFY(compareVersions(QStringLiteral("0.1.130"), QStringLiteral("0.1.13")) > 0);
        QCOMPARE(compareVersions(QStringLiteral("1.2"), QStringLiteral("1.2.0")), 0);
    }

    void anOfferIsMadeOnceInAWhile()
    {
        const qint64 hour = 3600 * 1000;
        const qint64 now = 1000 * hour;
        const UpdateInfo newer = build(QStringLiteral("0.20.460"));
        UpdateOffers offers;
        QVERIFY(updateDue(newer, QStringLiteral("0.19.452"), offers, now));
        // Not an older or the same build.
        QVERIFY(!updateDue(newer, QStringLiteral("0.20.460"), offers, now));
        QVERIFY(!updateDue(newer, QStringLiteral("0.21.470"), offers, now));
        // Put aside with Cancel: never again; a newer one gets through.
        offers.declined = newer.version;
        QVERIFY(!updateDue(newer, QStringLiteral("0.19.452"), offers, now));
        QVERIFY(updateDue(build(QStringLiteral("0.20.461")), QStringLiteral("0.19.452"), offers, now));
        // Put off with Later: not within the interval, then again.
        offers = UpdateOffers{QString(), newer.version, now - hour};
        QVERIFY(!updateDue(newer, QStringLiteral("0.19.452"), offers, now));
        offers.lastOfferedAt = now - (UPDATE_OFFER_INTERVAL_HOURS + 1) * hour;
        QVERIFY(updateDue(newer, QStringLiteral("0.19.452"), offers, now));
        // A clock moved back does not hold it off.
        offers.lastOfferedAt = now + hour;
        QVERIFY(updateDue(newer, QStringLiteral("0.19.452"), offers, now));
        // The hold ends when the check made for its end says it does.
        offers.lastOfferedAt = now;
        const qint64 held = offerHeldFor(offers, now);
        QCOMPARE(held, UPDATE_OFFER_INTERVAL_HOURS * hour);
        QVERIFY(!updateDue(newer, QStringLiteral("0.19.452"), offers, now + held - 1));
        QVERIFY(updateDue(newer, QStringLiteral("0.19.452"), offers, now + held));
        QCOMPARE(offerHeldFor(offers, now + held), qint64(0));
        QCOMPARE(offerHeldFor(offers, now - hour), qint64(0));
    }
};

QTEST_GUILESS_MAIN(TestUpdateCheck)
#include "test_updatecheck.moc"
