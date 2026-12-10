#pragma once

#include "updatecheck.h"

#include <QObject>
#include <QPointer>

#include <functional>
#include <optional>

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
//
// No box of the updater comes up while the program is busy (idle()): what a
// check or a download has to say waits for it, the offer and the restart
// question included, so that none stops an operation half way.
//
// One for the whole program (instance()), whichever window asks: one check,
// offer or download at a time, and one restart, which the project's window
// carries out for all windows.
class Updater : public QObject
{
    Q_OBJECT

public:
    static Updater *instance();

    // While one lives the program is busy for the updater: an operation
    // that runs a progress loop of its own (autorouter, autoplacer) holds
    // one, so no box comes up inside it.
    class Hold
    {
    public:
        Hold();
        ~Hold();
        Hold(const Hold &) = delete;
        Hold &operator=(const Hold &) = delete;
    };

    // Nothing held, no modal box or menu up, no mouse button down: a box of
    // the updater may come up.
    static bool idle();

    // The start-up check, a few seconds on, and then every five hours;
    // 'window', the project's, carries the boxes when no window is active.
    void startChecking(QWidget *window);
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
    // That the new build at 'program' did not start.
    static QString cannotStartText(const QString &program);

signals:
    // The new build is in place at 'program' and the user wants it run:
    // the program is to close and start it.
    void restartAsked(const QString &program);

private:
    explicit Updater(QObject *parent);
    // The window the boxes come up over: the active one, else the project's.
    QWidget *dialogParent() const;
    // Runs 'action' as soon as the program is idle(), now if it is.
    void whenIdle(std::function<void()> action);
    void runWhenIdle();
    void check(bool manual);
    // Tells what a check found, offering the build when there is one.
    void answerCheck(const std::optional<UpdateInfo> &info, bool manual);
    void offer(const UpdateInfo &info);
    // Fetches the build of 'info', unless it is beside the AppImage running
    // already.
    void download(const UpdateInfo &info);
    // Gives the file 'part', downloaded and checked, its name
    // (newAppImagePath()), and offers to restart with it.
    void install(const QString &part, const UpdateInfo &info);
    // Tells that the build of 'info' is in place at 'program' and offers to
    // restart with it.
    void askRestart(const QString &program, const UpdateInfo &info);
    // Where the AppImage of 'info' goes: beside the one running, under its
    // name in the release.
    static QString newAppImagePath(const UpdateInfo &info);
    // That nothing could be written beside the AppImage running, and why
    // when 'reason' is given.
    static QString cannotWriteText(const QString &reason);
    void message(const QString &text, bool error);
    // Writes that 'info' was shown and answered, now.
    static void markOffered(const UpdateInfo &info);

    QPointer<QWidget> m_window;
    QNetworkAccessManager *m_network;
    QTimer *m_timer;
    // Tries again an action waiting for the program to be idle.
    QTimer *m_idleTimer;
    std::function<void()> m_whenIdle;
    // One check, offer or download at a time, until what it has to say is
    // told.
    bool m_busy = false;
    // Hold objects alive.
    static int s_holds;
};

} // namespace ppcb
