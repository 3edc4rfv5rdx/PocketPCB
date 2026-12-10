#include "updater.h"

#include "appsettings.h"
#include "version.h"

#include <QApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <QPushButton>
#include <QTimer>

#include <algorithm>
#include <memory>

namespace ppcb {

namespace {

// The start-up check waits this long, not to slow the start; then it is
// made again this often while the program runs.
const int FIRST_CHECK_MS = 5000;
const int CHECK_EVERY_MS = 5 * 60 * 60 * 1000;
// A box held back while the program is busy is tried again this often.
const int IDLE_RETRY_MS = 2000;
// A server that says nothing for this long is unreachable.
const int TRANSFER_TIMEOUT_MS = 30000;
// The download is written beside the AppImage, under this ending until it
// is checked.
const char PART_SUFFIX[] = ".part";

// The AppImage running; empty for a program not run as one.
QString runningAppImage()
{
    return qEnvironmentVariable("APPIMAGE");
}

QNetworkRequest request(const QUrl &url)
{
    QNetworkRequest result(url);
    result.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                        QNetworkRequest::NoLessSafeRedirectPolicy);
    result.setTransferTimeout(TRANSFER_TIMEOUT_MS);
    return result;
}

} // namespace

Updater *Updater::instance()
{
    // Made on first use and kept until the program ends.
    static Updater *updater = new Updater(QCoreApplication::instance());
    return updater;
}

Updater::Updater(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
    , m_timer(new QTimer(this))
    , m_idleTimer(new QTimer(this))
{
    connect(m_timer, &QTimer::timeout, this, [this] { check(false); });
    m_idleTimer->setSingleShot(true);
    m_idleTimer->setInterval(IDLE_RETRY_MS);
    connect(m_idleTimer, &QTimer::timeout, this, &Updater::runWhenIdle);
}

int Updater::s_holds = 0;

Updater::Hold::Hold()
{
    ++s_holds;
}

Updater::Hold::~Hold()
{
    --s_holds;
}

QWidget *Updater::dialogParent() const
{
    QWidget *active = QApplication::activeWindow();
    return active != nullptr ? active : m_window.data();
}

bool Updater::idle()
{
    return s_holds == 0 && QApplication::activeModalWidget() == nullptr
           && QApplication::activePopupWidget() == nullptr
           && QGuiApplication::mouseButtons() == Qt::NoButton;
}

void Updater::whenIdle(std::function<void()> action)
{
    m_whenIdle = std::move(action);
    runWhenIdle();
}

void Updater::runWhenIdle()
{
    if (!m_whenIdle)
        return;
    if (!idle()) {
        m_idleTimer->start();
        return;
    }
    const std::function<void()> action = std::move(m_whenIdle);
    m_whenIdle = nullptr;
    action();
}

void Updater::startChecking(QWidget *window)
{
    m_window = window;
    QTimer::singleShot(FIRST_CHECK_MS, this, [this] { check(false); });
    m_timer->start(CHECK_EVERY_MS);
}

void Updater::checkNow()
{
    check(true);
}

QString Updater::checkNowTitle()
{
    return tr("Check for updates");
}

QString Updater::checkAtStartTitle()
{
    return tr("Check for updates at start");
}

bool Updater::replacesItself()
{
    return !runningAppImage().isEmpty();
}

void Updater::check(bool manual)
{
    // A second check while one is on would end in two offers of one build.
    if (m_busy)
        return;
    // Unasked, only when it is wanted and there is an AppImage to replace.
    if (!manual && (!AppSettings::checkUpdates() || !replacesItself()))
        return;
    m_busy = true;
    const QUrl manifestUrl = updateManifestUrl();
    QNetworkReply *reply = m_network->get(request(manifestUrl));
    connect(reply, &QNetworkReply::finished, this, [this, reply, manifestUrl, manual] {
        reply->deleteLater();
        // An HTTP status, any, means the server was reached.
        const UpdateAnswer answer = updateAnswer(
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).isValid(),
            reply->error() == QNetworkReply::NoError, reply->readAll(), manifestUrl);
        // Whatever it found is told once the program is free for it.
        whenIdle([this, answer, manual] { answerCheck(answer, manual); });
    });
}

void Updater::answerCheck(const UpdateAnswer &answer, bool manual)
{
    m_busy = false;
    if (answer.status == UpdateAnswer::Status::Unreachable) {
        if (manual)
            message(tr("Update server unreachable"), true);
        return;
    }
    if (answer.status == UpdateAnswer::Status::NoManifest) {
        if (manual)
            message(tr("No update information in the newest release"), false);
        return;
    }
    const UpdateInfo &info = *answer.info;
    const QString current = QLatin1String(appVersion());
    if (compareVersions(info.version, current) <= 0) {
        if (manual)
            message(tr("You are on the latest version") + QStringLiteral(" (") + current
                        + QLatin1Char(')'),
                    false);
        return;
    }
    if (!manual && !updateDue(info, current, AppSettings::updateOffers(),
                              QDateTime::currentMSecsSinceEpoch()))
        return;
    offer(info);
}

void Updater::offer(const UpdateInfo &info)
{
    m_busy = true;
    QMessageBox box(QMessageBox::Information, tr("Update available"),
                    tr("Version") + QStringLiteral(": ") + info.version + QStringLiteral("\n")
                        + tr("Installed") + QStringLiteral(": ")
                        + QLatin1String(appVersion()),
                    QMessageBox::NoButton, dialogParent());
    QPushButton *later = box.addButton(tr("Later"), QMessageBox::RejectRole);
    QPushButton *cancel = box.addButton(tr("Cancel"), QMessageBox::DestructiveRole);
    QPushButton *update = box.addButton(tr("Update"), QMessageBox::AcceptRole);
    box.setDefaultButton(update);
    box.setEscapeButton(later);
    box.exec();
    m_busy = false;
    // Answered whichever way: not put up again for a while, and checked
    // again when that while is over, not only at the next regular check.
    markOffered(info);
    QTimer::singleShot(int(offerHeldFor(AppSettings::updateOffers(),
                                        QDateTime::currentMSecsSinceEpoch())),
                       Qt::PreciseTimer, this, [this] { check(false); });
    if (box.clickedButton() == cancel) {
        UpdateOffers offers = AppSettings::updateOffers();
        offers.declined = info.version;
        AppSettings::setUpdateOffers(offers);
    } else if (box.clickedButton() == update) {
        // Nothing here to replace: the build is on its release's page.
        if (!replacesItself())
            QDesktopServices::openUrl(latestReleaseUrl());
        else
            download(info);
    }
}

void Updater::markOffered(const UpdateInfo &info)
{
    UpdateOffers offers = AppSettings::updateOffers();
    offers.lastOffered = info.version;
    offers.lastOfferedAt = QDateTime::currentMSecsSinceEpoch();
    AppSettings::setUpdateOffers(offers);
}

QString Updater::newAppImagePath(const UpdateInfo &info)
{
    return QFileInfo(runningAppImage()).dir().filePath(QFileInfo(info.url.path()).fileName());
}

void Updater::download(const UpdateInfo &info)
{
    // Downloaded already, by this AppImage started again or by another one
    // beside it: nothing to fetch, only the restart to offer.
    const QString target = newAppImagePath(info);
    if (isUpdateFile(target, info)) {
        // One fetched by a browser cannot be run as it is.
        QFile::setPermissions(target, QFile::permissions(target) | QFileDevice::ExeOwner);
        askRestart(target, info);
        return;
    }
    const QString partPath = target + QLatin1String(PART_SUFFIX);
    auto part = std::make_shared<QFile>(partPath);
    if (!part->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        message(cannotWriteText(part->errorString()), true);
        return;
    }
    m_busy = true;
    // Why writing the download failed; empty while it has not.
    auto writeError = std::make_shared<QString>();
    auto *progress = new QProgressDialog(tr("Downloading") + QStringLiteral("…"), tr("Cancel"),
                                         0, int(std::max<qint64>(info.size / 1024, 0)),
                                         dialogParent());
    progress->setWindowModality(Qt::WindowModal);
    progress->setMinimumDuration(0);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setValue(0);
    QNetworkReply *reply = m_network->get(request(info.url));
    // A write that fails stops the download: what is on disk is no longer
    // what came.
    connect(reply, &QNetworkReply::readyRead, this, [reply, part, writeError] {
        const QByteArray data = reply->readAll();
        if (writeError->isEmpty() && part->write(data) != data.size()) {
            *writeError = part->errorString();
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, progress,
            [progress](qint64 received, qint64 total) {
                if (total > 0)
                    progress->setMaximum(int(total / 1024));
                progress->setValue(int(received / 1024));
            });
    connect(progress, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
    // The window it is over may go first (a version copy): it goes with it,
    // and the download stops as with Cancel.
    connect(progress, &QObject::destroyed, reply, &QNetworkReply::abort);
    const QPointer<QProgressDialog> shown(progress);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, part, writeError, shown, info] {
        reply->deleteLater();
        // Gone at once, so that its modality does not hold back what follows.
        if (shown) {
            shown->hide();
            shown->deleteLater();
        }
        const QByteArray rest = reply->readAll();
        if (writeError->isEmpty() && part->write(rest) != rest.size())
            *writeError = part->errorString();
        // The buffer goes to disk here: a write refused now is caught too.
        if (writeError->isEmpty() && !part->flush())
            *writeError = part->errorString();
        part->close();
        // What went wrong, told to the user; a download the user stopped
        // goes without a word.
        QString failure;
        bool stopped = false;
        if (!writeError->isEmpty())
            failure = cannotWriteText(*writeError);
        else if (reply->error() == QNetworkReply::OperationCanceledError)
            stopped = true;
        else if (reply->error() != QNetworkReply::NoError)
            failure = tr("Download failed") + QStringLiteral(": ") + reply->errorString();
        // Read back from the disk: the file put in place is the one checked.
        else if (!isUpdateFile(part->fileName(), info))
            failure = tr("Download was corrupted");
        const bool done = failure.isEmpty() && !stopped;
        if (!done)
            part->remove();
        const QString path = part->fileName();
        // The answer waits until the program is free for it.
        whenIdle([this, done, failure, path, info] {
            m_busy = false;
            if (done)
                install(path, info);
            else if (!failure.isEmpty())
                message(failure, true);
        });
    });
}

void Updater::install(const QString &part, const UpdateInfo &info)
{
    // Under its own name beside the one running, which stays as it is. A
    // file of that name already there gives way; the one running goes on
    // from the file it has open.
    const QString target = newAppImagePath(info);
    QFile::setPermissions(part, QFile::permissions(runningAppImage()) | QFileDevice::ExeOwner);
    QFile::remove(target);
    if (!QFile::rename(part, target)) {
        QFile::remove(part);
        message(cannotWriteText(QString()), true);
        return;
    }
    askRestart(target, info);
}

void Updater::askRestart(const QString &program, const UpdateInfo &info)
{
    QMessageBox box(QMessageBox::Question, tr("Update available"),
                    tr("Version %1 is installed").arg(info.version) + QStringLiteral(". ")
                        + tr("Restart now") + QLatin1Char('?'),
                    QMessageBox::NoButton, dialogParent());
    QPushButton *restart = box.addButton(tr("Restart"), QMessageBox::AcceptRole);
    box.addButton(tr("Later"), QMessageBox::RejectRole);
    box.setDefaultButton(restart);
    box.exec();
    if (box.clickedButton() == restart)
        emit restartAsked(program);
}

QString Updater::cannotStartText(const QString &program)
{
    return tr("Cannot start %1").arg(program);
}

QString Updater::cannotWriteText(const QString &reason)
{
    const QString text = tr("Cannot write next to %1").arg(runningAppImage());
    return reason.isEmpty() ? text : text + QStringLiteral(": ") + reason;
}

void Updater::message(const QString &text, bool error)
{
    const QString title = checkNowTitle();
    if (error)
        QMessageBox::warning(dialogParent(), title, text);
    else
        QMessageBox::information(dialogParent(), title, text);
}

} // namespace ppcb
