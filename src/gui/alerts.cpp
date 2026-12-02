#include "alerts.h"

#include "appsettings.h"
#include "paint.h"

#include <QCheckBox>
#include <QLabel>
#include <QMessageBox>

namespace ppcb {

namespace {

bool boxesAreShown = true;

} // namespace

void Alerts::show(QWidget *parent, const Alert &alert,
                  const std::function<void(const Alert &)> &status)
{
    if (alert.isEmpty())
        return;
    if (status)
        status(alert);
    if (alert.level == AlertLevel::Info || !boxesAreShown)
        return;
    const QString title = QCoreApplication::applicationName();
    if (alert.level == AlertLevel::Error) {
        QMessageBox::critical(parent, title, alert.text);
        return;
    }
    QStringList hidden = AppSettings::hiddenWarnings();
    if (!alert.key.isEmpty() && hidden.contains(alert.key))
        return;
    QMessageBox box(QMessageBox::Warning, title, alert.text, QMessageBox::Ok, parent);
    box.setObjectName(QStringLiteral("warningBox"));
    QCheckBox *again = nullptr;
    if (!alert.key.isEmpty()) {
        again = new QCheckBox(tr("Do not show again"), &box);
        box.setCheckBox(again);
    }
    box.exec();
    if (again != nullptr && again->isChecked()) {
        hidden.append(alert.key);
        AppSettings::setHiddenWarnings(hidden);
    }
}

void Alerts::showInLabel(QLabel *label, const Alert &alert)
{
    QString style;
    if (alert.level == AlertLevel::Error)
        style = QStringLiteral("color: %1;").arg(paintcolor::error().name());
    else if (alert.level == AlertLevel::Warning)
        style = QStringLiteral("color: %1;").arg(paintcolor::warning().name());
    label->setStyleSheet(style);
    label->setText(alert.text);
}

void Alerts::setBoxesShown(bool shown)
{
    boxesAreShown = shown;
}

bool Alerts::boxesShown()
{
    return boxesAreShown;
}

QString Alerts::showWarningsAgainTitle()
{
    return tr("Show all warnings again");
}

} // namespace ppcb
