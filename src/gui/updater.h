#pragma once

#include "updatecheck.h"

#include <QObject>
#include <QPointer>

class QNetworkAccessManager;
class QTimer;
class QWidget;

namespace ppcb {

// The program brought up to date from its newest GitHub release
// (updatecheck.h), as the author's Android programs once were.
//
// A check reads only the manifest; nothing is downloaded before the user
// says so. The start-up check, repeated every five hours while it runs,
// stays silent unless there is a newer build to offer, and offers one the
// user answered only as updateDue() allows; it is off with
// AppSettings::checkUpdates(), and in a program not run as an AppImage,
// which has nothing to replace. The check behind Help > Check for updates
// says what it found either way.
//
// The offer: Update downloads the AppImage with a progress that can be
// stopped, checks its SHA-256, puts it beside the one running under its own
// name, leaving that one as it is, and offers to restart with it; outside an
// AppImage it opens the release's page instead. Later puts the build off for a while,
// Cancel for good; a newer one is offered all the same.
class Updater : public QObject
{
    Q_OBJECT

public:
    explicit Updater(QWidget *window);

    // The start-up check, a few seconds on, and then every five hours.
    void startChecking();
    // The check behind the menu.
    void checkNow();

    // The menu items: Help > Check for updates, Settings > Check for
    // updates at start.
    static QString checkNowTitle();
    static QString checkAtStartTitle();
    // Run as an AppImage, the program downloads a new build in its place;
    // otherwise an update is only its release page and nothing is checked
    // unasked.
    static bool replacesItself();

signals:
    // The new build is in place at 'program' and the user wants it run:
    // the program is to close and start it.
    void restartAsked(const QString &program);

private:
    void check(bool manual);
    void offer(const UpdateInfo &info);
    void download(const UpdateInfo &info);
    // Gives the file 'part', downloaded and checked, its name
    // (newAppImagePath()), and offers to restart with it.
    void install(const QString &part, const UpdateInfo &info);
    // Where the AppImage of 'info' goes: beside the one running, under its
    // name in the release.
    static QString newAppImagePath(const UpdateInfo &info);
    // That nothing could be written beside the AppImage running, and why
    // when 'reason' is given.
    static QString cannotWriteText(const QString &reason);
    void message(const QString &text, bool error);
    // Writes that 'info' was shown and answered, now.
    static void markOffered(const UpdateInfo &info);

    QWidget *m_window;
    QNetworkAccessManager *m_network;
    QTimer *m_timer;
    // One check, offer or download at a time.
    bool m_busy = false;
};

} // namespace ppcb
