#include "printdialog.h"
#include "document.h"
#include "objectid.h"
#include "paint.h"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QRegularExpression>
#include <QToolButton>
#include <QtTest>

using namespace ppcb;

namespace {

const double DOTS_PER_MM = 10;

// Layer 'print.layer' of 'board' printed as 'print' asks onto a white picture
// 20 mm square, 1:1 at DOTS_PER_MM.
QImage printed(const Board &board, const BoardPrint &print)
{
    QImage image(int(20 * DOTS_PER_MM), int(20 * DOTS_PER_MM), QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.scale(DOTS_PER_MM, DOTS_PER_MM);
    paintBoardLayerPrint(painter, board, Library(), {}, print, QRectF(2, 2, 16, 16));
    painter.end();
    return image;
}

QColor at(const QImage &image, double xMm, double yMm)
{
    return image.pixelColor(int(xMm * DOTS_PER_MM), int(yMm * DOTS_PER_MM));
}

} // namespace

class TestPrintDialog : public QObject
{
    Q_OBJECT

private slots:
    // A via is copper with a centre hole; a track of the other side is
    // not printed.
    void viaHasItsCentreHoleOtherSideLeftOut()
    {
        Board board;
        Via via;
        via.id = newObjectId();
        via.at = Point{mmToNm(10), mmToNm(10)};
        via.size = mmToNm(2);
        via.drill = mmToNm(1);
        board.vias.append(via);
        Track track;
        track.id = newObjectId();
        track.side = BoardSide::Bottom;
        track.width = mmToNm(1);
        track.from = Point{mmToNm(4), mmToNm(5)};
        track.to = Point{mmToNm(16), mmToNm(5)};
        board.tracks.append(track);

        BoardPrint print;
        print.side = BoardSide::Top;
        print.registrationMarks = false;
        QImage image = printed(board, print);
        QCOMPARE(at(image, 10, 10), QColor(Qt::white));
        QCOMPARE(at(image, 10.75, 10), QColor(Qt::black));
        QCOMPARE(at(image, 10, 5), QColor(Qt::white));

        print.inverted = true;
        image = printed(board, print);
        QCOMPARE(at(image, 10, 10), QColor(Qt::black));
        QCOMPARE(at(image, 10.75, 10), QColor(Qt::white));
        QCOMPARE(at(image, 10, 5), QColor(Qt::black));

        print.side = BoardSide::Bottom;
        print.inverted = false;
        image = printed(board, print);
        QCOMPARE(at(image, 10, 5), QColor(Qt::black));
    }

    // The silkscreen of the top has the wire of a wire link; its copper
    // has only the link's pads.
    void silkscreenHasTheLinkWire()
    {
        Board board;
        WireLink link;
        link.id = newObjectId();
        link.from = Point{mmToNm(4), mmToNm(15)};
        link.to = Point{mmToNm(16), mmToNm(15)};
        link.size = mmToNm(2);
        link.drill = mmToNm(1);
        board.links.append(link);
        BoardPrint print;
        print.registrationMarks = false;
        QImage image = printed(board, print);
        QCOMPARE(at(image, 10, 15), QColor(Qt::white));
        QCOMPARE(at(image, 4.75, 15), QColor(Qt::black));
        print.layer = BoardPrintLayer::Silkscreen;
        image = printed(board, print);
        QCOMPARE(at(image, 10, 15), QColor(Qt::black));
    }

    // A hole without a pad: a circle at its edge and a cross over its
    // middle, on either side.
    void bareHoleHasCircleAndCross()
    {
        Board board;
        MountingHole hole;
        hole.id = newObjectId();
        hole.at = Point{mmToNm(10), mmToNm(10)};
        hole.drill = mmToNm(3);
        board.holes.append(hole);
        BoardPrint print;
        print.registrationMarks = false;
        for (const BoardSide side : {BoardSide::Top, BoardSide::Bottom}) {
            print.side = side;
            const QImage image = printed(board, print);
            QCOMPARE(at(image, 11.4, 10), QColor(Qt::black));
            QCOMPARE(at(image, 10, 10), QColor(Qt::black));
            QCOMPARE(at(image, 10, 8.65), QColor(Qt::black));
            QCOMPARE(at(image, 10.7, 10.7), QColor(Qt::white));
            QCOMPARE(at(image, 12, 10), QColor(Qt::white));
        }
    }

    // Copies that do not share a page go on pages of their own.
    void copiesGoOnPages()
    {
        Document document;
        Design design = document.design();
        for (const auto &[x, y] : {std::pair{0, 0}, std::pair{150, 0}, std::pair{150, 150},
                                   std::pair{0, 150}}) {
            OutlineCorner corner;
            corner.at = Point{mmToNm(x), mmToNm(y)};
            design.board.outline.append(corner);
        }
        document.change(QStringLiteral("Outline"), design);

        QBuffer buffer;
        QVERIFY(buffer.open(QIODevice::WriteOnly));
        QPdfWriter writer(&buffer);
        writer.setPageLayout(QPageLayout(QPageSize(QPageSize::A4), QPageLayout::Portrait,
                                         QMarginsF()));
        BoardPrint print;
        print.copies = 3;
        bool fits = false;
        QVERIFY(paintBoardPages(writer, QSizeF(210, 297), writer.resolution() / 25.4, document,
                                print, fits));
        QVERIFY(fits);
        buffer.close();
        const QString text = QString::fromLatin1(buffer.data());
        QCOMPARE(text.count(QRegularExpression(QStringLiteral("/Type\\s*/Page\\b"))), 3);
    }

    // The dialog shows a picture of a copy, which follows the choices.
    void thePreviewFollowsTheChoices()
    {
        Design design = newDesign(QStringLiteral("amp"));
        for (const Point &corner : {Point{0, 0}, Point{mmToNm(40), 0},
                                    Point{mmToNm(40), mmToNm(20)}, Point{0, mmToNm(20)}})
            design.board.outline.append(OutlineCorner{corner, 0});
        Document document;
        document.change(QStringLiteral("Outline"), design);
        PrintDialog dialog(document, PrintSubject::Board, -1, BoardView(), QString(), false);
        auto *preview = dialog.findChild<QLabel *>(QStringLiteral("printPreview"));
        QVERIFY(preview != nullptr);
        const QImage plain = preview->pixmap().toImage();
        QVERIFY(!plain.isNull());
        // Twice as wide as high, as the board.
        QVERIFY(plain.width() > plain.height());
        dialog.findChild<QCheckBox *>(QStringLiteral("printInverted"))->setChecked(true);
        const QImage negative = preview->pixmap().toImage();
        QVERIFY(negative != plain);
        // The middle of the board is black in the negative.
        QCOMPARE(negative.pixelColor(negative.width() / 2, negative.height() / 2),
                 QColor(Qt::black));
        QCOMPARE(dialog.choice().subject, PrintSubject::Board);
    }

    // A part put aside beside the board is not of it: its pad is not in the
    // copy, though within the room of the registration marks, and its
    // side's silkscreen is not offered for it alone.
    void partsOffTheBoardAreNotPrinted()
    {
        Design design = newDesign(QStringLiteral("amp"));
        design.board.copper = CopperSides::Both;
        for (const Point &corner : {Point{0, 0}, Point{mmToNm(40), 0},
                                    Point{mmToNm(40), mmToNm(20)}, Point{0, mmToNm(20)}})
            design.board.outline.append(OutlineCorner{corner, 0});
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = mmToNm(2);
        pad.hole = mmToNm(0.8);
        Footprint footprint;
        footprint.pads = {pad};
        design.library.footprints.insert(QStringLiteral("one"), footprint);
        Placement inside;
        inside.id = newObjectId();
        inside.footprint = QStringLiteral("one");
        inside.designator = QStringLiteral("U1");
        inside.at = Point{mmToNm(10), mmToNm(10)};
        Placement beside = inside;
        beside.id = newObjectId();
        beside.designator = QStringLiteral("U2");
        beside.side = BoardSide::Bottom;
        beside.at = Point{mmToNm(44), mmToNm(10)};
        design.board.placements = {inside, beside};
        Document document;
        document.change(QStringLiteral("Parts"), design);

        PrintDialog dialog(document, PrintSubject::Board, -1, BoardView(), QString(), false);
        auto *subject = dialog.findChild<QComboBox *>(QStringLiteral("printSubject"));
        QVERIFY(subject->findText(QStringLiteral("Top silkscreen")) >= 0);
        QCOMPARE(subject->findText(QStringLiteral("Bottom silkscreen")), -1);
        subject->setCurrentIndex(subject->findText(QStringLiteral("Top copper")));
        QVERIFY(dialog.findChild<QCheckBox *>(QStringLiteral("printMirrored"))->isChecked());
        const QImage image =
            dialog.findChild<QLabel *>(QStringLiteral("printPreview"))->pixmap().toImage();
        // The copy runs from -7.6 to 47.6 mm, mirrored about its middle:
        // its right edge on the left.
        const double right = 47.6;
        const double dotsPerMm = image.width() / 55.2;
        const auto inked = [&](double xMm, double yMm) {
            const double x = (right - xMm) * dotsPerMm;
            const double y = (yMm + 7.6) * dotsPerMm;
            const int reach = int(0.9 * dotsPerMm);
            for (int dx = -reach; dx <= reach; ++dx) {
                for (int dy = -reach; dy <= reach; ++dy) {
                    if (image.pixelColor(int(x) + dx, int(y) + dy) == QColor(Qt::black))
                        return true;
                }
            }
            return false;
        };
        QVERIFY(inked(10, 10));
        QVERIFY(!inked(44, 10));
    }

    // On the schematic it starts on the sheet shown, all of them when none
    // is; the picture is the page of the sheet, and goes through them.
    void schematicStartsOnTheSheetShown()
    {
        Document document;
        Design design = document.design();
        Sheet tall;
        tall.id = newObjectId();
        tall.portrait = true;
        design.schematic.sheets.append(tall);
        document.change(QStringLiteral("Sheet"), design);

        PrintDialog second(document, PrintSubject::Schematic, 1, BoardView(), QString(), false);
        PrintChoice choice = second.choice();
        QCOMPARE(choice.subject, PrintSubject::Schematic);
        QCOMPARE(choice.fromSheet, 1);
        QCOMPARE(choice.toSheet, 1);
        const QImage upright =
            second.findChild<QLabel *>(QStringLiteral("printPreview"))->pixmap().toImage();
        QVERIFY(upright.height() > upright.width());

        PrintDialog all(document, PrintSubject::Schematic, -1, BoardView(), QString(), false);
        choice = all.choice();
        QCOMPARE(choice.fromSheet, 0);
        QCOMPARE(choice.toSheet, 1);
        auto *preview = all.findChild<QLabel *>(QStringLiteral("printPreview"));
        // The first sheet lies.
        QVERIFY(preview->pixmap().toImage().width() > preview->pixmap().toImage().height());
        all.findChild<QToolButton *>(QStringLiteral("printNextPage"))->click();
        QVERIFY(preview->pixmap().toImage().height() > preview->pixmap().toImage().width());
        // The board's choices are off for the schematic.
        QVERIFY(!all.findChild<QCheckBox *>(QStringLiteral("printMirrored"))->isEnabled());
    }

    // The board in three dimensions and the bill of materials are in the
    // list too, and start it when asked.
    void boardIn3dAndBomAreChoices()
    {
        Document document;
        PrintDialog board3d(document, PrintSubject::Board3d, -1, BoardView(), QString(), false);
        QCOMPARE(board3d.choice().subject, PrintSubject::Board3d);
        PrintDialog bom(document, PrintSubject::Bom, -1, BoardView(),
                        QStringLiteral("<h3>BOM</h3>"), true);
        QCOMPARE(bom.choice().subject, PrintSubject::Bom);
        const QImage page =
            bom.findChild<QLabel *>(QStringLiteral("printPreview"))->pixmap().toImage();
        QVERIFY(page.height() > page.width());
        QVERIFY(bom.findChild<QPushButton *>(QStringLiteral("printToPdf"))->isDefault());
    }
};

QTEST_MAIN(TestPrintDialog)
#include "test_printdialog.moc"
