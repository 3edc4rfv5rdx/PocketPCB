#include "isometric.h"

#include <QImage>
#include <QPainter>
#include <QtTest>

using namespace ppcb;

namespace {

// The faces of 'faces' turned to a viewer above, in front and to the right.
int seen(const QList<SolidFace> &faces)
{
    int count = 0;
    for (const SolidFace &face : faces) {
        if (face.normal.x + face.normal.y + face.normal.z > 0)
            ++count;
    }
    return count;
}

// Whether 'image' has a pixel mostly of red, or of blue with 'blue'.
bool hasColor(const QImage &image, bool blue)
{
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QColor color = image.pixelColor(x, y);
            const int main = blue ? color.blue() : color.red();
            const int other = blue ? color.red() : color.blue();
            if (main > 2 * std::max(other, color.green()) + 20 && main > 60)
                return true;
        }
    }
    return false;
}

} // namespace

class TestIsometric : public QObject
{
    Q_OBJECT

private slots:
    void aBoxShowsThreeFaces()
    {
        const QList<SolidFace> box = boxFaces(QRectF(0, 0, 4, 2), 0, 3, Qt::black);
        QCOMPARE(box.size(), 6);
        QCOMPARE(seen(box), 3);
    }

    void cylindersShowTheirTopOrNearEndAndHalfTheirSide()
    {
        const QList<SolidFace> upright = uprightFaces(QRectF(0, 0, 4, 4), 0, 6, Qt::black);
        // The round side in pieces, the top and the bottom.
        QCOMPARE(upright.size(), 34);
        const QList<SolidFace> lying = lyingFaces(QRectF(0, 0, 6, 2), 0, Qt::black);
        QCOMPARE(lying.size(), 34);
        QVERIFY(seen(lying) > 10 && seen(lying) < 24);
        // Its axis along the longer side, as high as it is thick.
        double top = 0;
        for (const SolidFace &face : lying) {
            for (const Point3 &corner : face.corners)
                top = std::max(top, corner.z);
        }
        QVERIFY(std::abs(top - 2) < 1e-9);
    }

    void aFootprintStandsOnABoardWithItsBody()
    {
        Footprint footprint;
        Pad pad;
        pad.at = Point{0, 0};
        pad.sizeX = pad.sizeY = 1800000;
        pad.hole = 1000000;
        footprint.pads = {pad};
        // The board, the pad and its hole.
        QCOMPARE(footprintFaces(footprint).size(), 8);
        Body body;
        body.shape = BodyShape::Box;
        body.sizeX = body.sizeY = 3000000;
        body.height = 2000000;
        body.color = QStringLiteral("#c03030");
        footprint.body = body;
        const QList<SolidFace> faces = footprintFaces(footprint);
        QCOMPARE(faces.size(), 14);
        QCOMPARE(faces.last().color, QColor(QStringLiteral("#c03030")));

        // Painted: something of the body's colour is there.
        QImage image(200, 150, QImage::Format_RGB32);
        image.fill(Qt::white);
        QPainter painter(&image);
        paintIsometric(painter, faces, QRectF(0, 0, 200, 150));
        painter.end();
        bool red = false;
        for (int y = 0; y < image.height() && !red; ++y) {
            for (int x = 0; x < image.width() && !red; ++x) {
                const QColor color = image.pixelColor(x, y);
                red = color.red() > 2 * color.green() + 20 && color.red() > 60;
            }
        }
        QVERIFY(red);
    }

    void leadsGoFromThePadsIntoTheBody()
    {
        const Coord mm = 1000000;
        const auto pad = [](const QString &number, Coord x, Coord hole) {
            Pad pad;
            pad.number = number;
            pad.at = Point{x, 0};
            pad.sizeX = pad.sizeY = 2 * hole;
            pad.hole = hole;
            return pad;
        };
        // A lying resistor: two leads, each up and then level into its end,
        // at the height of its axis.
        Footprint resistor;
        resistor.pads = {pad(QStringLiteral("1"), -4 * mm, mm), pad(QStringLiteral("2"), 4 * mm, mm)};
        Body lying;
        lying.shape = BodyShape::Lying;
        lying.sizeX = 4 * mm;
        lying.sizeY = 2 * mm;
        lying.raised = mm / 2;
        resistor.body = lying;
        const QList<QList<SolidFace>> leads = leadSolids(resistor);
        QVERIFY(leads.size() > 2);
        double high = 0;
        for (const QList<SolidFace> &piece : leads) {
            for (const SolidFace &face : piece) {
                for (const Point3 &corner : face.corners)
                    high = std::max(high, corner.z);
            }
        }
        // The axis 1.5 mm high, the wire 0.75 mm thick.
        QVERIFY(std::abs(high - (1.5 + 0.375)) < 0.01);
        // An upright body on the board over its pads: no leads seen; raised,
        // one straight leg each.
        Footprint led;
        led.pads = {pad(QStringLiteral("1"), -mm, mm), pad(QStringLiteral("2"), mm, mm)};
        Body upright;
        upright.shape = BodyShape::Upright;
        upright.sizeX = upright.sizeY = 5 * mm;
        upright.height = 8 * mm;
        led.body = upright;
        QCOMPARE(leadSolids(led).size(), 0);
        upright.raised = mm;
        led.body = upright;
        QCOMPARE(leadSolids(led).size(), 2);
        // The hole of a screw has no lead; without a body nothing has.
        led.pads.append(pad(QString(), 0, 3 * mm));
        QCOMPARE(leadSolids(led).size(), 2);
        led.body.reset();
        QCOMPARE(leadSolids(led).size(), 0);
    }

    void aHoleStaysOpenSeenAtASlant()
    {
        Design design;
        const Coord mm = 1000000;
        for (const Point &at : {Point{0, 0}, Point{40 * mm, 0}, Point{40 * mm, 40 * mm},
                                Point{0, 40 * mm}})
            design.board.outline.append(OutlineCorner{at, 0});
        // A large hole in the middle, without a ring.
        MountingHole hole;
        hole.at = Point{20 * mm, 20 * mm};
        hole.drill = 20 * mm;
        design.board.holes.append(hole);
        for (const double tilt : {50.0, -50.0}) {
            BoardView view;
            view.turn = 30;
            view.tilt = tilt;
            QImage image(300, 300, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            paintBoard3d(painter, design, {}, view, QRectF(0, 0, 300, 300));
            painter.end();
            // The middle of the picture is the hole: the white behind it.
            QCOMPARE(image.pixelColor(150, 150), QColor(Qt::white));
        }
    }

    void aBoardShowsThePartsOfTheSideSeen()
    {
        Design design;
        const Coord mm = 1000000;
        for (const Point &at : {Point{0, 0}, Point{40 * mm, 0}, Point{40 * mm, 30 * mm},
                                Point{0, 30 * mm}})
            design.board.outline.append(OutlineCorner{at, 0});
        // A red body on the top, a blue one under the board, both well inside it.
        for (const bool top : {true, false}) {
            Footprint footprint;
            Body body;
            body.shape = BodyShape::Box;
            body.sizeX = body.sizeY = 8 * mm;
            body.height = 4 * mm;
            body.color = top ? QStringLiteral("#d02020") : QStringLiteral("#2020d0");
            footprint.body = body;
            const QString name = top ? QStringLiteral("red") : QStringLiteral("blue");
            design.library.footprints.insert(name, footprint);
            Placement placement;
            placement.footprint = name;
            placement.at = top ? Point{12 * mm, 15 * mm} : Point{28 * mm, 15 * mm};
            placement.side = top ? BoardSide::Top : BoardSide::Bottom;
            design.board.placements.append(placement);
        }
        const auto painted = [&design](const BoardView &view) {
            QImage image(300, 240, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            paintBoard3d(painter, design, {}, view, QRectF(0, 0, 300, 240));
            painter.end();
            return image;
        };
        // Under the board with 'bottom'.
        const auto seenFrom = [](double turn, double tilt, bool bottom) {
            BoardView view;
            view.turn = turn;
            view.tilt = bottom ? -tilt : tilt;
            return view;
        };
        // From any way round, from a corner's height or straight over it.
        for (const double tilt : {ISOMETRIC_TILT, 90.0}) {
            for (const double turn : {0.0, 45.0, 100.0, 225.0, 315.0}) {
                const QImage top = painted(seenFrom(turn, tilt, false));
                QVERIFY(hasColor(top, false));
                QVERIFY(!hasColor(top, true));
                const QImage bottom = painted(seenFrom(turn, tilt, true));
                QVERIFY(hasColor(bottom, true));
                QVERIFY(!hasColor(bottom, false));
            }
        }
        // From the side both show, one over the board and one under it.
        for (const double turn : {0.0, 90.0, 180.0, 270.0}) {
            const QImage side = painted(seenFrom(turn, 0, false));
            QVERIFY(hasColor(side, false));
            QVERIFY(hasColor(side, true));
            int redLow = 0;
            int blueHigh = side.height();
            for (int y = 0; y < side.height(); ++y) {
                for (int x = 0; x < side.width(); ++x) {
                    const QColor color = side.pixelColor(x, y);
                    if (color.red() > 2 * std::max(color.blue(), color.green()) + 20)
                        redLow = std::max(redLow, y);
                    if (color.blue() > 2 * std::max(color.red(), color.green()) + 20)
                        blueHigh = std::min(blueHigh, y);
                }
            }
            QVERIFY(redLow < blueHigh);
        }

        // The real size: a millimetre of the board fitted into 300 pixels
        // of a 40 mm board is some pixels; twice the pixels, twice the zoom.
        const BoardView view;
        const QRectF target(0, 0, 300, 240);
        const double one = board3dActualZoom(design, view, target, 4);
        QVERIFY(one > 0.1 && one < 10);
        QVERIFY(std::abs(board3dActualZoom(design, view, target, 8) - 2 * one) < 1e-9);
    }
};

QTEST_GUILESS_MAIN(TestIsometric)
#include "test_isometric.moc"
