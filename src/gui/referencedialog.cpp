#include "referencedialog.h"

#include "paint.h"
#include "reference.h"
#include "smdreference.h"

#include <QFont>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QRadioButton>
#include <QTabWidget>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

namespace ppcb {

namespace {

// The resistor shown at first, in ohms, and the capacitor's code.
constexpr double FIRST_OHMS = 4700;
const char FIRST_CAPACITOR_CODE[] = "104";
const char FIRST_INDUCTOR_CODE[] = "101";
// A cell of the column of colours a band is chosen from, in pixels.
constexpr int CELL_WIDTH = 56;
constexpr int CELL_HEIGHT = 20;
// The window on the pages of tables is at least this large, in pixels.
constexpr QSize TABLES_SIZE(680, 520);

// A table of rows of text under 'headings'.
QTreeWidget *textTable(const QStringList &headings, QWidget *parent)
{
    QTreeWidget *table = new QTreeWidget(parent);
    table->setColumnCount(int(headings.size()));
    table->setHeaderLabels(headings);
    table->setRootIsDecorated(false);
    table->setAlternatingRowColors(true);
    table->setUniformRowHeights(true);
    return table;
}

// The columns of 'table' as wide as what is in them.
void fitColumns(QTreeWidget *table)
{
    for (int i = 0; i < table->columnCount(); ++i)
        table->resizeColumnToContents(i);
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

// Black or white, whichever reads on 'back'.
QColor textOn(const QColor &back)
{
    return back.lightness() > 140 ? Qt::black : Qt::white;
}

// A column of colours, each with what it means on the band, under a band
// clicked: a click on one chooses it, a click elsewhere closes it.
class ColourColumn : public QWidget
{
public:
    struct Cell
    {
        int colour = 0;
        QString text;
    };

    ColourColumn(const QList<Cell> &cells, const std::function<void(int)> &chosen)
        : QWidget(nullptr, Qt::Popup)
        , m_cells(cells)
        , m_chosen(chosen)
    {
        setAttribute(Qt::WA_DeleteOnClose);
        setFixedSize(CELL_WIDTH, CELL_HEIGHT * int(cells.size()));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        for (int i = 0; i < m_cells.size(); ++i) {
            const QRect cell(0, i * CELL_HEIGHT, CELL_WIDTH, CELL_HEIGHT);
            const QColor back = bandColour(m_cells.at(i).colour);
            painter.fillRect(cell, back);
            painter.setPen(Qt::darkGray);
            painter.drawRect(cell.adjusted(0, 0, -1, -1));
            painter.setPen(textOn(back));
            painter.drawText(cell, Qt::AlignCenter, m_cells.at(i).text);
        }
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int i = int(event->position().y()) / CELL_HEIGHT;
        if (rect().contains(event->position().toPoint()) && i >= 0 && i < m_cells.size())
            m_chosen(m_cells.at(i).colour);
        close();
    }

private:
    QList<Cell> m_cells;
    std::function<void(int)> m_chosen;
};

} // namespace

QString toleranceText(int colour)
{
    for (const ToleranceBand &band : toleranceBands()) {
        if (band.colour == colour)
            return QStringLiteral("±") + QString::number(band.percent) + QLatin1Char('%');
    }
    return {};
}

QRectF resistorBodyRect(const QRectF &rect)
{
    return QRectF(rect.left() + rect.width() * 0.15, rect.center().y() - rect.height() * 0.35,
                  rect.width() * 0.7, rect.height() * 0.7);
}

QList<QRectF> resistorBandRects(const QRectF &rect, int count)
{
    const QRectF body = resistorBodyRect(rect);
    QList<QRectF> rects;
    for (const BandSpan &span : bandSpans(count))
        rects.append(QRectF(body.left() + body.width() * span.from, body.top(),
                            body.width() * (span.to - span.from), body.height()));
    return rects;
}

void paintResistor(QPainter &painter, const QRectF &rect, const QList<int> &bands)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    const double middle = rect.center().y();
    // The leads, and the body over them.
    painter.setPen(QPen(Qt::gray, 3));
    painter.drawLine(QPointF(rect.left(), middle), QPointF(rect.right(), middle));
    const QRectF body = resistorBodyRect(rect);
    painter.setPen(QPen(Qt::darkGray, 1));
    painter.setBrush(QColor(225, 200, 150));
    painter.drawRoundedRect(body, body.height() / 3, body.height() / 3);
    const QList<QRectF> rects = resistorBandRects(rect, int(bands.size()));
    for (int i = 0; i < rects.size(); ++i) {
        const int colour = bands.at(i);
        painter.setBrush(colour < 0 ? QColor(Qt::lightGray) : bandColour(colour));
        painter.drawRect(rects.at(i));
    }
    painter.restore();
}

// The resistor drawn with its bands: the digit bands and the multiplier
// together, the tolerance band apart at the right; grey when there are no
// bands for the value. A click on a band opens the colours it may take.
class BandsPicture : public QWidget
{
public:
    // 'chosen' is told the band (the last the tolerance one) and its colour.
    BandsPicture(const QStringList &names, const std::function<void(int, int)> &chosen,
                 QWidget *parent)
        : QWidget(parent)
        , m_names(names)
        , m_chosen(chosen)
    {
        setMinimumSize(150, 36);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
    }

    QSize sizeHint() const override { return QSize(240, 48); }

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
        paintResistor(painter, QRectF(rect()), QList<int>(m_bands) << m_tolerance);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int band = bandAt(event->position());
        setCursor(band >= 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
        const int colour = band >= 0 ? colourOf(band) : -1;
        if (colour >= 0)
            QToolTip::showText(event->globalPosition().toPoint(),
                               m_names.at(colour) + QLatin1Char(' ') + meaning(band, colour),
                               this);
        else
            QToolTip::hideText();
    }

    // On the release, so that the release of the same click does not close
    // the column it opens.
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int band = bandAt(event->position());
        if (band < 0)
            return;
        // The colours the band may take.
        QList<ColourColumn::Cell> cells;
        if (band == tolerance()) {
            for (const ToleranceBand &tolerance : toleranceBands())
                cells.append({tolerance.colour, meaning(band, tolerance.colour)});
        } else {
            const int last = band == multiplier() ? BAND_COLOURS - 1 : 9;
            for (int colour = 0; colour <= last; ++colour)
                cells.append({colour, meaning(band, colour)});
        }
        ColourColumn *column =
            new ColourColumn(cells, [this, band](int colour) { m_chosen(band, colour); });
        const QRectF at = bandRects().at(band);
        column->move(
            mapToGlobal(QPoint(int(at.center().x()) - CELL_WIDTH / 2, int(at.bottom()))));
        column->show();
    }

private:
    int multiplier() const { return int(m_bands.size()) - 1; }
    int tolerance() const { return int(m_bands.size()); }
    int colourOf(int band) const { return band == tolerance() ? m_tolerance : m_bands.at(band); }

    // What 'colour' stands for on 'band': a digit, a multiplier, a tolerance.
    QString meaning(int band, int colour) const
    {
        if (band == tolerance())
            return toleranceText(colour);
        if (band == multiplier())
            return multiplierText(colour);
        return QString::number(colour);
    }

    // The bands, the tolerance one last.
    QList<QRectF> bandRects() const
    {
        return resistorBandRects(QRectF(rect()), int(m_bands.size()) + 1);
    }

    int bandAt(const QPointF &point) const
    {
        const QList<QRectF> rects = bandRects();
        for (int i = 0; i < rects.size(); ++i) {
            // A little wider than drawn, so that a narrow band is easy to hit.
            const double reach = rects.at(i).width() * 0.3;
            if (rects.at(i).adjusted(-reach, 0, reach, 0).contains(point))
                return i;
        }
        return -1;
    }

    QStringList m_names;
    std::function<void(int, int)> m_chosen;
    QList<int> m_bands;
    int m_tolerance = BAND_GOLD;
};

ReferenceDialog::ReferenceDialog(QWidget *parent) : QDialog(parent)
{
    setWindowTitle(title());
    m_pages = new QTabWidget(this);
    m_pages->addTab(codesPage(), tr("Codes"));
    m_pages->addTab(packagesPage(), tr("SMD packages"));
    m_pages->addTab(markingsPage(), tr("SMD markings"));
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->addWidget(m_pages);
    connect(m_pages, &QTabWidget::currentChanged, this, &ReferenceDialog::fitPage);
    resize(minimumSizeHint());
}

QWidget *ReferenceDialog::codesPage()
{
    QWidget *page = new QWidget(this);
    // The resistor: its value, its bands and its SMD codes.
    // Each box named in bold on a line over it. The bands of a resistor, or
    // of an inductor in microhenries, are chosen at the start of that line.
    QWidget *units = new QWidget(page);
    QHBoxLayout *unitsRow = new QHBoxLayout(units);
    unitsRow->setContentsMargins(0, 0, 0, 0);
    m_ohmBands = new QRadioButton(QStringLiteral("Ω"), units);
    m_henryBands = new QRadioButton(QStringLiteral("µH"), units);
    m_ohmBands->setChecked(true);
    unitsRow->addWidget(m_ohmBands);
    unitsRow->addWidget(m_henryBands);
    m_bandsTitle = new QLabel(tr("Resistor"), units);
    QFont bold = m_bandsTitle->font();
    bold.setBold(true);
    m_bandsTitle->setFont(bold);
    unitsRow->addSpacing(unitsRow->spacing() * 2);
    unitsRow->addWidget(m_bandsTitle);
    unitsRow->addStretch();
    QGroupBox *resistor = new QGroupBox(page);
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
    m_picture = new BandsPicture(
        colourNames(), [this](int band, int colour) { bandChosen(band, colour); }, resistor);
    resistorGrid->addWidget(m_picture, 1, 0, 1, 4);
    m_noBands = new QLabel(tr("No bands of this count for this value"), resistor);
    m_noBands->setWordWrap(true);
    QPalette warning = m_noBands->palette();
    warning.setColor(QPalette::WindowText, paintcolor::error());
    m_noBands->setPalette(warning);
    // Shown and hidden, it keeps its room, so that nothing moves.
    QSizePolicy keepRoom = m_noBands->sizePolicy();
    keepRoom.setRetainSizeWhenHidden(true);
    m_noBands->setSizePolicy(keepRoom);
    resistorGrid->addWidget(m_noBands, 2, 0, 1, 4);
    m_smd = new QLineEdit(resistor);
    m_eia96 = new QLineEdit(resistor);
    resistorGrid->addWidget(new QLabel(QStringLiteral("SMD"), resistor), 3, 0);
    resistorGrid->addWidget(m_smd, 3, 1);
    resistorGrid->addWidget(new QLabel(QStringLiteral("EIA-96"), resistor), 3, 2);
    resistorGrid->addWidget(m_eia96, 3, 3);

    // The capacitor: its code and its value.
    QGroupBox *capacitor = new QGroupBox(page);
    QLabel *capacitorTitle = new QLabel(tr("Capacitor"), page);
    capacitorTitle->setFont(bold);
    QHBoxLayout *capacitorRow = new QHBoxLayout(capacitor);
    m_capacitorCode = new QLineEdit(capacitor);
    m_capacitorCode->setObjectName(QStringLiteral("capacitorCode"));
    m_capacitorValue = new QLineEdit(capacitor);
    m_capacitorValue->setObjectName(QStringLiteral("capacitorValue"));
    m_capacitorMicrofarads = new QLabel(capacitor);
    m_capacitorTolerance = new QLabel(capacitor);
    capacitorRow->addWidget(new QLabel(tr("Code"), capacitor));
    capacitorRow->addWidget(m_capacitorCode);
    capacitorRow->addWidget(new QLabel(QStringLiteral("="), capacitor));
    capacitorRow->addWidget(m_capacitorValue);
    capacitorRow->addWidget(m_capacitorMicrofarads);
    capacitorRow->addWidget(m_capacitorTolerance);

    // The SMD inductor: its code and its value.
    QGroupBox *inductor = new QGroupBox(page);
    QLabel *inductorTitle = new QLabel(tr("SMD inductor"), page);
    inductorTitle->setFont(bold);
    QHBoxLayout *inductorRow = new QHBoxLayout(inductor);
    m_inductorCode = new QLineEdit(inductor);
    m_inductorCode->setObjectName(QStringLiteral("inductorCode"));
    m_inductorValue = new QLineEdit(inductor);
    m_inductorValue->setObjectName(QStringLiteral("inductorValue"));
    m_inductorTolerance = new QLabel(inductor);
    inductorRow->addWidget(new QLabel(tr("Code"), inductor));
    inductorRow->addWidget(m_inductorCode);
    inductorRow->addWidget(new QLabel(QStringLiteral("="), inductor));
    inductorRow->addWidget(m_inductorValue);
    inductorRow->addWidget(m_inductorTolerance);

    // The fields as narrow as their codes need, so that the window may be
    // made small.
    for (QLineEdit *edit :
         {m_value, m_smd, m_eia96, m_capacitorCode, m_capacitorValue, m_inductorCode,
          m_inductorValue})
        edit->setMinimumWidth(edit->fontMetrics().horizontalAdvance(QStringLiteral("0000000")));
    for (QLineEdit *edit : {m_smd, m_eia96, m_capacitorCode, m_inductorCode})
        edit->setMaximumWidth(edit->fontMetrics().horizontalAdvance(QStringLiteral("00000000000")));

    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->addWidget(units);
    layout->addWidget(resistor);
    layout->addWidget(capacitorTitle);
    layout->addWidget(capacitor);
    layout->addWidget(inductorTitle);
    layout->addWidget(inductor);
    layout->addStretch();

    connect(m_value, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> value = valueOf(text);
        markUnreadable(m_value, !value);
        if (value)
            showBands(*value, Source::Value);
    });
    connect(m_smd, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> ohms = smdValue(text);
        markUnreadable(m_smd, !ohms);
        if (ohms)
            showBands(*ohms, Source::Smd);
    });
    connect(m_eia96, &QLineEdit::textEdited, this, [this](const QString &text) {
        const std::optional<double> ohms = eia96Value(text);
        markUnreadable(m_eia96, !ohms);
        if (ohms)
            showBands(*ohms, Source::Eia96);
    });
    connect(m_fiveBands, &QRadioButton::toggled, this,
            [this] { showBands(m_bandsValue, Source::None); });
    // The same bands read in the other unit.
    connect(m_henryBands, &QRadioButton::toggled, this, [this](bool henries) {
        m_bandsTitle->setText(henries ? tr("Inductor") : tr("Resistor"));
        m_smd->setEnabled(!henries);
        m_eia96->setEnabled(!henries);
        showBands(m_bandsValue, Source::None);
    });
    connect(m_capacitorCode, &QLineEdit::textEdited, this, &ReferenceDialog::capacitorCodeEdited);
    connect(m_capacitorValue, &QLineEdit::textEdited, this,
            &ReferenceDialog::capacitorValueEdited);
    connect(m_inductorCode, &QLineEdit::textEdited, this, &ReferenceDialog::inductorCodeEdited);
    connect(m_inductorValue, &QLineEdit::textEdited, this, &ReferenceDialog::inductorValueEdited);

    showBands(FIRST_OHMS, Source::None);
    m_capacitorCode->setText(QLatin1String(FIRST_CAPACITOR_CODE));
    capacitorCodeEdited();
    m_inductorCode->setText(QLatin1String(FIRST_INDUCTOR_CODE));
    inductorCodeEdited();
    return page;
}

QWidget *ReferenceDialog::packagesPage()
{
    QTreeWidget *table = textTable({tr("Package"), tr("Size, mm"), tr("Parts"),
                                    tr("Resistor, W"), tr("Pin pitch, mm"),
                                    tr("Soldering by hand"), tr("Mark on the part")},
                                   this);
    table->setObjectName(QStringLiteral("smdPackages"));
    const auto number = [](double value) {
        return value > 0 ? QString::number(value) : QString();
    };
    for (const SmdPackage &package : smdPackages())
        new QTreeWidgetItem(table, {package.name, package.size, useName(package.use),
                                    number(package.power), number(package.pitch),
                                    solderingName(package.soldering), markText(package.use)});
    fitColumns(table);
    return table;
}

QWidget *ReferenceDialog::markingsPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    m_marking = new QLineEdit(page);
    m_marking->setObjectName(QStringLiteral("smdMarking"));
    m_marking->setPlaceholderText(tr("Code on the part, or the name of a part"));
    m_marking->setClearButtonEnabled(true);
    layout->addWidget(m_marking);
    m_markings = textTable({tr("Code"), tr("Part"), tr("What it is"), tr("Limits"),
                            tr("Package"), tr("Pins 1, 2, 3")},
                           page);
    m_markings->setObjectName(QStringLiteral("smdMarkings"));
    layout->addWidget(m_markings, 1);
    QLabel *note = new QLabel(tr("Makers put the same code on different parts: compare the "
                                 "package, and check the part with a tester"),
                              page);
    note->setWordWrap(true);
    layout->addWidget(note);
    connect(m_marking, &QLineEdit::textChanged, this, &ReferenceDialog::showMarkings);
    showMarkings();
    // By every marking there is; a search leaves the widths alone.
    fitColumns(m_markings);
    return page;
}

void ReferenceDialog::showMarkings()
{
    m_markings->clear();
    for (const SmdMarking &marking : smdMarkingsOf(m_marking->text()))
        new QTreeWidgetItem(m_markings, {marking.code, marking.part, kindName(marking.kind),
                                         marking.ratings, marking.package, marking.pins});
}

void ReferenceDialog::fitPage(int page)
{
    if (page == 0) {
        if (m_codesSize.isValid())
            resize(m_codesSize);
        m_codesSize = QSize();
        return;
    }
    if (!m_codesSize.isValid())
        m_codesSize = size();
    resize(size().expandedTo(TABLES_SIZE));
}

QString ReferenceDialog::kindName(SmdKind kind)
{
    switch (kind) {
    case SmdKind::Npn:
        return tr("NPN transistor");
    case SmdKind::Pnp:
        return tr("PNP transistor");
    case SmdKind::NMosfet:
        return tr("N-channel MOSFET");
    case SmdKind::PMosfet:
        return tr("P-channel MOSFET");
    case SmdKind::Diode:
        return tr("Diode");
    case SmdKind::DiodesInSeries:
        return tr("Two diodes in series");
    case SmdKind::DiodesCommonCathode:
        return tr("Two diodes, common cathode");
    case SmdKind::DiodesCommonAnode:
        return tr("Two diodes, common anode");
    case SmdKind::Schottky:
        return tr("Schottky diode");
    case SmdKind::SchottkyInSeries:
        return tr("Two Schottky diodes in series");
    case SmdKind::SchottkyCommonCathode:
        return tr("Two Schottky diodes, common cathode");
    case SmdKind::SchottkyCommonAnode:
        return tr("Two Schottky diodes, common anode");
    case SmdKind::Zener:
        return tr("Zener diode");
    case SmdKind::Regulator:
        return tr("Voltage regulator");
    }
    return {};
}

QString ReferenceDialog::useName(SmdUse use)
{
    switch (use) {
    case SmdUse::Passive:
        return tr("Resistors, ceramic capacitors");
    case SmdUse::Tantalum:
        return tr("Tantalum capacitors");
    case SmdUse::Electrolytic:
        return tr("Electrolytic capacitors");
    case SmdUse::Led:
        return tr("LEDs");
    case SmdUse::Diode:
        return tr("Diodes");
    case SmdUse::Transistor:
        return tr("Transistors, small regulators");
    case SmdUse::PowerTransistor:
        return tr("Power transistors, regulators");
    case SmdUse::Chip:
        return tr("Chips");
    }
    return {};
}

QString ReferenceDialog::markText(SmdUse use)
{
    switch (use) {
    case SmdUse::Tantalum:
        return tr("Stripe: plus");
    case SmdUse::Electrolytic:
        return tr("Black segment: minus");
    case SmdUse::Led:
        return tr("Green mark or cut corner: usually the cathode");
    case SmdUse::Diode:
        return tr("Stripe: cathode");
    case SmdUse::Chip:
        return tr("Dot or bevelled side: pin 1");
    case SmdUse::Passive:
    case SmdUse::Transistor:
    case SmdUse::PowerTransistor:
        break;
    }
    return {};
}

QString ReferenceDialog::solderingName(SmdSoldering soldering)
{
    switch (soldering) {
    case SmdSoldering::Easy:
        return tr("Easy");
    case SmdSoldering::Fair:
        return tr("With some practice");
    case SmdSoldering::Hard:
        return tr("Hard");
    }
    return {};
}

QStringList ReferenceDialog::colourNames()
{
    return {tr("Black"),  tr("Brown"), tr("Red"),  tr("Orange"), tr("Yellow"), tr("Green"),
            tr("Blue"),   tr("Violet"), tr("Grey"), tr("White"),  tr("Gold"),   tr("Silver")};
}

QString ReferenceDialog::title()
{
    return tr("Reference");
}

int ReferenceDialog::digitBands() const
{
    return m_fiveBands->isChecked() ? 3 : 2;
}

bool ReferenceDialog::inductorBands() const
{
    return m_henryBands->isChecked();
}

QString ReferenceDialog::valueText(double value) const
{
    return inductorBands() ? formatValue(value * 1e-6, QStringLiteral("H"))
                           : formatValue(value, QStringLiteral("Ω"));
}

std::optional<double> ReferenceDialog::valueOf(const QString &text) const
{
    const std::optional<double> value = parseValue(text);
    if (value && inductorBands())
        return *value * 1e6;
    return value;
}

void ReferenceDialog::showBands(double value, Source source)
{
    m_bandsValue = value;
    if (source != Source::Value) {
        m_value->setText(valueText(value));
        markUnreadable(m_value, false);
    }
    const std::optional<QList<int>> bands = resistorBands(value, digitBands());
    m_bands = bands ? *bands : QList<int>(digitBands() + 1, -1);
    m_noBands->setVisible(!bands);
    m_picture->setBands(m_bands, m_tolerance);
    // The SMD codes are a resistor's only.
    if (source != Source::Smd) {
        // Three characters where they are enough, else four.
        QString code = inductorBands() ? QString() : smdCode(value, 3);
        if (code.isEmpty() && !inductorBands())
            code = smdCode(value, 4);
        m_smd->setText(code);
        markUnreadable(m_smd, false);
    }
    if (source != Source::Eia96) {
        m_eia96->setText(inductorBands() ? QString() : eia96Code(value));
        markUnreadable(m_eia96, false);
    }
}

void ReferenceDialog::bandChosen(int band, int colour)
{
    // The tolerance band changes the picture only.
    if (band == m_bands.size()) {
        m_tolerance = colour;
        m_picture->setBands(m_bands, m_tolerance);
        return;
    }
    // Bands not there for the value shown are black.
    QList<int> bands = m_bands;
    for (int &shown : bands)
        shown = std::max(shown, 0);
    bands[band] = colour;
    const int multiplier = bands.takeLast();
    showBands(bandsValue(bands, multiplier), Source::Bands);
}

void ReferenceDialog::capacitorCodeEdited()
{
    const std::optional<Marking> marking = capacitorValue(m_capacitorCode->text());
    markUnreadable(m_capacitorCode, !marking);
    if (!marking)
        return;
    m_capacitorValue->setText(formatValue(marking->value, QStringLiteral("F")));
    markUnreadable(m_capacitorValue, false);
    m_capacitorMicrofarads->setText(QStringLiteral("= ") + formatMicrofarads(marking->value));
    QStringList details;
    if (marking->volts > 0)
        details.append(QString::number(marking->volts) + QStringLiteral(" V"));
    if (!marking->tolerance.isEmpty())
        details.append(marking->tolerance);
    m_capacitorTolerance->setText(details.join(QStringLiteral(", ")));
}

void ReferenceDialog::capacitorValueEdited()
{
    const std::optional<double> farads = parseValue(m_capacitorValue->text());
    markUnreadable(m_capacitorValue, !farads);
    if (!farads)
        return;
    // A value with no code leaves the code empty, not another's.
    m_capacitorCode->setText(capacitorCode(*farads));
    markUnreadable(m_capacitorCode, false);
    m_capacitorMicrofarads->setText(QStringLiteral("= ") + formatMicrofarads(*farads));
    m_capacitorTolerance->clear();
}

void ReferenceDialog::inductorCodeEdited()
{
    const std::optional<Marking> marking = inductorValue(m_inductorCode->text());
    markUnreadable(m_inductorCode, !marking);
    if (!marking)
        return;
    m_inductorValue->setText(formatValue(marking->value, QStringLiteral("H")));
    markUnreadable(m_inductorValue, false);
    m_inductorTolerance->setText(marking->tolerance);
}

void ReferenceDialog::inductorValueEdited()
{
    const std::optional<double> henries = parseValue(m_inductorValue->text());
    markUnreadable(m_inductorValue, !henries);
    if (!henries)
        return;
    // A value with no code leaves the code empty, not another's.
    m_inductorCode->setText(inductorCode(*henries));
    markUnreadable(m_inductorCode, false);
    m_inductorTolerance->clear();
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
