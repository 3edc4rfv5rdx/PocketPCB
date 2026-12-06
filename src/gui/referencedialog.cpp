#include "referencedialog.h"

#include "paint.h"
#include "reference.h"

#include <QComboBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPixmap>
#include <QRadioButton>
#include <QVBoxLayout>

#include <cmath>

namespace ppcb {

namespace {

// The resistor shown at first, in ohms, and the capacitor's code.
constexpr double FIRST_OHMS = 4700;
const char FIRST_CAPACITOR_CODE[] = "104";
// The side of the colour swatch of a band in its list, in pixels.
constexpr int SWATCH_SIZE = 12;

QIcon swatch(int colour)
{
    QPixmap pixmap(SWATCH_SIZE, SWATCH_SIZE);
    pixmap.fill(bandColour(colour));
    QPainter painter(&pixmap);
    painter.setPen(Qt::darkGray);
    painter.drawRect(0, 0, SWATCH_SIZE - 1, SWATCH_SIZE - 1);
    return QIcon(pixmap);
}

// What the multiplier band 'colour' multiplies by: ×0.01, ×100, ×1k.
QString multiplierText(int colour)
{
    const int power = bandPower(colour);
    const double factor = std::pow(10.0, power);
    QString text = power < 3 ? QString::number(factor) : formatValue(factor, QString());
    text.remove(QLatin1Char(' '));
    return QStringLiteral("×") + text;
}

// The band 'colour' chosen in 'box', whose items carry their colours.
void chooseColour(QComboBox *box, int colour)
{
    const int index = box->findData(colour);
    if (index >= 0)
        box->setCurrentIndex(index);
}

} // namespace

// The resistor drawn with its bands: the digit bands and the multiplier
// together, the tolerance band apart at the right; grey when there are no
// bands for the value.
class BandsPicture : public QWidget
{
public:
    explicit BandsPicture(QWidget *parent) : QWidget(parent) { setMinimumSize(240, 48); }

    void setBands(const QList<int> &bands, int tolerance)
    {
        m_bands = bands;
        m_tolerance = tolerance;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const double middle = height() / 2.0;
        // The leads, and the body over them.
        painter.setPen(QPen(Qt::gray, 3));
        painter.drawLine(QPointF(0, middle), QPointF(width(), middle));
        const QRectF body(width() * 0.15, middle - height() * 0.35, width() * 0.7, height() * 0.7);
        painter.setPen(QPen(Qt::darkGray, 1));
        painter.setBrush(QColor(225, 200, 150));
        painter.drawRoundedRect(body, body.height() / 3, body.height() / 3);
        // The bands: the first ones a band apart, the tolerance one further.
        const double band = body.width() / 12;
        const auto draw = [&](double x, int colour) {
            painter.setBrush(colour < 0 ? QColor(Qt::lightGray) : bandColour(colour));
            painter.drawRect(QRectF(x, body.top(), band, body.height()));
        };
        double x = body.left() + band * 1.5;
        for (const int colour : std::as_const(m_bands)) {
            draw(x, colour);
            x += band * 1.6;
        }
        draw(body.right() - band * 2, m_tolerance);
    }

private:
    QList<int> m_bands;
    int m_tolerance = -1;
};

ReferenceDialog::ReferenceDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title());
    const QString colourNames[BAND_COLOURS] = {
        tr("Black"), tr("Brown"), tr("Red"),    tr("Orange"), tr("Yellow"), tr("Green"),
        tr("Blue"),  tr("Violet"), tr("Grey"), tr("White"),  tr("Gold"),   tr("Silver")};

    // The resistor: its value, its bands and its SMD codes.
    QGroupBox *resistor = new QGroupBox(tr("Resistor"), this);
    QGridLayout *resistorGrid = new QGridLayout(resistor);
    m_value = new QLineEdit(resistor);
    resistorGrid->addWidget(new QLabel(tr("Value"), resistor), 0, 0);
    resistorGrid->addWidget(m_value, 0, 1);
    QHBoxLayout *count = new QHBoxLayout;
    count->addWidget(new QLabel(tr("Bands"), resistor));
    m_fourBands = new QRadioButton(QStringLiteral("4"), resistor);
    m_fiveBands = new QRadioButton(QStringLiteral("5"), resistor);
    m_fourBands->setChecked(true);
    count->addWidget(m_fourBands);
    count->addWidget(m_fiveBands);
    count->addStretch();
    resistorGrid->addLayout(count, 0, 2, 1, 2);
    m_picture = new BandsPicture(resistor);
    resistorGrid->addWidget(m_picture, 1, 0, 1, 4);
    QHBoxLayout *bands = new QHBoxLayout;
    for (int i = 0; i < 3; ++i) {
        QComboBox *digit = new QComboBox(resistor);
        for (int colour = 0; colour <= 9; ++colour)
            digit->addItem(swatch(colour),
                           QStringLiteral("%1 %2").arg(colour).arg(colourNames[colour]), colour);
        m_digits.append(digit);
        bands->addWidget(digit);
    }
    m_multiplier = new QComboBox(resistor);
    for (int colour = 0; colour < BAND_COLOURS; ++colour)
        m_multiplier->addItem(swatch(colour),
                              colourNames[colour] + QLatin1Char(' ') + multiplierText(colour),
                              colour);
    bands->addWidget(m_multiplier);
    m_tolerance = new QComboBox(resistor);
    for (const ToleranceBand &tolerance : toleranceBands())
        m_tolerance->addItem(swatch(tolerance.colour),
                             colourNames[tolerance.colour] + QStringLiteral(" ±")
                                 + QString::number(tolerance.percent) + QLatin1Char('%'),
                             tolerance.colour);
    chooseColour(m_tolerance, BAND_GOLD);
    bands->addWidget(m_tolerance);
    resistorGrid->addLayout(bands, 2, 0, 1, 4);
    m_noBands = new QLabel(tr("No bands of this count for this value"), resistor);
    // Shown and hidden, it and the third digit band keep their room, so that
    // nothing moves.
    const auto keepRoom = [](QWidget *widget) {
        QSizePolicy policy = widget->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        widget->setSizePolicy(policy);
    };
    keepRoom(m_noBands);
    keepRoom(m_digits.last());
    QPalette warning = m_noBands->palette();
    warning.setColor(QPalette::WindowText, paintcolor::error());
    m_noBands->setPalette(warning);
    resistorGrid->addWidget(m_noBands, 3, 0, 1, 4);
    m_smd = new QLineEdit(resistor);
    m_eia96 = new QLineEdit(resistor);
    resistorGrid->addWidget(new QLabel(QStringLiteral("SMD"), resistor), 4, 0);
    resistorGrid->addWidget(m_smd, 4, 1);
    resistorGrid->addWidget(new QLabel(QStringLiteral("EIA-96"), resistor), 4, 2);
    resistorGrid->addWidget(m_eia96, 4, 3);

    // The capacitor: its code and its value.
    QGroupBox *capacitor = new QGroupBox(tr("Capacitor"), this);
    QHBoxLayout *capacitorRow = new QHBoxLayout(capacitor);
    m_capacitorCode = new QLineEdit(capacitor);
    m_capacitorValue = new QLineEdit(capacitor);
    m_capacitorTolerance = new QLabel(capacitor);
    capacitorRow->addWidget(new QLabel(tr("Code"), capacitor));
    capacitorRow->addWidget(m_capacitorCode);
    capacitorRow->addWidget(new QLabel(QStringLiteral("="), capacitor));
    capacitorRow->addWidget(m_capacitorValue);
    capacitorRow->addWidget(m_capacitorTolerance);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(resistor);
    layout->addWidget(capacitor);

    connect(m_value, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> ohms = parseValue(text);
        markUnreadable(m_value, !ohms);
        if (ohms)
            showResistor(*ohms, Source::Value);
    });
    connect(m_smd, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> ohms = smdValue(text);
        markUnreadable(m_smd, !ohms);
        if (ohms)
            showResistor(*ohms, Source::Smd);
    });
    connect(m_eia96, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> ohms = eia96Value(text);
        markUnreadable(m_eia96, !ohms);
        if (ohms)
            showResistor(*ohms, Source::Eia96);
    });
    for (QComboBox *box : std::as_const(m_digits))
        connect(box, &QComboBox::currentIndexChanged, this, &ReferenceDialog::bandsEdited);
    connect(m_multiplier, &QComboBox::currentIndexChanged, this, &ReferenceDialog::bandsEdited);
    // The tolerance changes the picture only.
    connect(m_tolerance, &QComboBox::currentIndexChanged, this, [this] {
        if (!m_filling)
            showResistor(m_ohms, Source::None);
    });
    connect(m_fiveBands, &QRadioButton::toggled, this, &ReferenceDialog::bandsCountChanged);
    connect(m_capacitorCode, &QLineEdit::textEdited, this, &ReferenceDialog::capacitorCodeEdited);
    connect(m_capacitorValue, &QLineEdit::textEdited, this,
            &ReferenceDialog::capacitorValueEdited);

    m_digits.last()->setVisible(false);
    showResistor(FIRST_OHMS, Source::None);
    m_capacitorCode->setText(QLatin1String(FIRST_CAPACITOR_CODE));
    capacitorCodeEdited();
}

QString ReferenceDialog::title()
{
    return tr("Reference");
}

int ReferenceDialog::digitBands() const
{
    return m_fiveBands->isChecked() ? 3 : 2;
}

void ReferenceDialog::showResistor(double ohms, Source source)
{
    m_ohms = ohms;
    m_filling = true;
    if (source != Source::Value) {
        m_value->setText(formatValue(ohms, QStringLiteral("Ω")));
        markUnreadable(m_value, false);
    }
    const std::optional<QList<int>> bands = resistorBands(ohms, digitBands());
    if (bands) {
        for (int i = 0; i < digitBands(); ++i)
            chooseColour(m_digits.at(i), bands->at(i));
        chooseColour(m_multiplier, bands->last());
    }
    m_noBands->setVisible(!bands);
    m_picture->setBands(bands ? *bands : QList<int>(digitBands() + 1, -1),
                        m_tolerance->currentData().toInt());
    if (source != Source::Smd) {
        // Three characters where they are enough, else four.
        QString code = smdCode(ohms, 3);
        if (code.isEmpty())
            code = smdCode(ohms, 4);
        m_smd->setText(code);
        markUnreadable(m_smd, false);
    }
    if (source != Source::Eia96) {
        m_eia96->setText(eia96Code(ohms));
        markUnreadable(m_eia96, false);
    }
    m_filling = false;
}

void ReferenceDialog::bandsEdited()
{
    if (m_filling)
        return;
    QList<int> digits;
    for (int i = 0; i < digitBands(); ++i)
        digits.append(m_digits.at(i)->currentData().toInt());
    showResistor(bandsValue(digits, m_multiplier->currentData().toInt()), Source::Bands);
}

void ReferenceDialog::bandsCountChanged()
{
    m_digits.last()->setVisible(digitBands() == 3);
    showResistor(m_ohms, Source::None);
}

void ReferenceDialog::capacitorCodeEdited()
{
    const std::optional<CapacitorMarking> marking = capacitorValue(m_capacitorCode->text());
    markUnreadable(m_capacitorCode, !marking);
    if (!marking)
        return;
    m_capacitorValue->setText(formatCapacitance(marking->farads));
    markUnreadable(m_capacitorValue, false);
    m_capacitorTolerance->setText(marking->tolerance);
}

void ReferenceDialog::capacitorValueEdited()
{
    const std::optional<double> farads = parseValue(m_capacitorValue->text());
    const QString code = farads ? capacitorCode(*farads) : QString();
    markUnreadable(m_capacitorValue, code.isEmpty());
    if (code.isEmpty())
        return;
    m_capacitorCode->setText(code);
    markUnreadable(m_capacitorCode, false);
    m_capacitorTolerance->clear();
}

void ReferenceDialog::markUnreadable(QLineEdit *edit, bool unreadable)
{
    // Readable, it takes the colours of the window again.
    QPalette palette;
    if (unreadable) {
        palette = edit->palette();
        palette.setColor(QPalette::Text, paintcolor::error());
    }
    edit->setPalette(palette);
}

} // namespace ppcb
