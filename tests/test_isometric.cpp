#include "isometric.h"
#include "reference.h"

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

    // Bands are told only for a body that is painted with them.
    void onlyACylinderCarriesBands()
    {
        Library library;
        Placement placement;
        placement.designator = QStringLiteral("R1");
        placement.value = QStringLiteral("10k");
        placement.footprint = QStringLiteral("fp");
        Footprint footprint;
        Body body;
        body.sizeX = 6000000;
        body.sizeY = 2000000;
        body.height = 2000000;
        for (const BodyShape shape : {BodyShape::Box, BodyShape::Lying, BodyShape::Upright}) {
            body.shape = shape;
            footprint.bodies = {body};
            library.footprints.insert(QStringLiteral("fp"), footprint);
            QCOMPARE(placementBands(placement, library).isEmpty(), shape == BodyShape::Box);
        }
        // No footprint, no bands.
        library.footprints.clear();
        QVERIFY(placementBands(placement, library).isEmpty());
    }

    void anUprightResistorCarriesItsBandsFromTheBottom()
    {
        Footprint footprint;
        Body body;
        body.shape = BodyShape::Upright;
        body.sizeX = body.sizeY = 2500000;
        body.height = 6000000;
        body.color = QStringLiteral("#e6c2ac");
        footprint.bodies = {body};
        // Brown, black, orange, gold: 10k.
        const QList<int> bands = {1, 0, 3, BAND_GOLD};
        const QList<QList<SolidFace>> solids = bodySolids(footprint, bands);
        QCOMPARE(solids.size(), 1);
        // The lowest band face is brown, the highest gold.
        double brownZ = -1;
        double goldZ = 100;
        for (const SolidFace &face : solids.first()) {
            if (face.color == bandColour(1))
                brownZ = std::max(brownZ, face.corners.first().z);
            if (face.color == bandColour(BAND_GOLD))
                goldZ = std::min(goldZ, face.corners.first().z);
        }
        QVERIFY(brownZ > 0 && goldZ < 100);
        QVERIFY(brownZ < goldZ);
        // Without bands it is one colour, as before.
        QCOMPARE(bodySolids(footprint).first().size(), 34);
    }

    // A part's own colour goes to the pieces as coloured as the first.
    void aBodyTakesAColourButItsOtherPieces()
    {
        Footprint footprint;
        QVERIFY(bodyColor(footprint).isEmpty());
        Body plastic;
        plastic.sizeX = plastic.sizeY = 3000000;
        plastic.height = 2000000;
        plastic.color = QStringLiteral("#cc2828");
        Body metal = plastic;
        metal.color = QStringLiteral("#b4b4b4");
        Body same = plastic;
        same.color = QStringLiteral("#CC2828");
        footprint.bodies = {plastic, metal, same};
        QCOMPARE(bodyColor(footprint), QStringLiteral("#cc2828"));
        QVERIFY(withBodyColor(footprint, QString()) == footprint);
        const QString green = QStringLiteral("#30c030");
        const Footprint coloured = withBodyColor(footprint, green);
        QCOMPARE(coloured.bodies.at(0).color, green);
        QCOMPARE(coloured.bodies.at(1).color, metal.color);
        QCOMPARE(coloured.bodies.at(2).color, green);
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
        footprint.bodies = {body};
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
        resistor.bodies = {lying};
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
        // A radial capacitor laid down: its two leads go into its end side
        // by side, not into one point on its axis.
        Footprint laid;
        laid.pads = {pad(QStringLiteral("1"), -2540000, mm), pad(QStringLiteral("2"), 2540000, mm)};
        Body can;
        can.shape = BodyShape::Lying;
        can.sizeX = 10 * mm;
        can.sizeY = 16 * mm;
        can.height = 10 * mm;
        can.offset = Point{0, 9500000};
        laid.bodies = {can};
        bool left = false;
        bool right = false;
        for (const QList<SolidFace> &piece : leadSolids(laid)) {
            for (const SolidFace &face : piece) {
                for (const Point3 &corner : face.corners) {
                    QVERIFY(std::abs(corner.x) > 1.5);
                    (corner.x < 0 ? left : right) = true;
                }
            }
        }
        QVERIFY(left && right);
        // An upright body on the board over its pads: no leads seen; raised,
        // one straight leg each.
        Footprint led;
        led.pads = {pad(QStringLiteral("1"), -mm, mm), pad(QStringLiteral("2"), mm, mm)};
        Body upright;
        upright.shape = BodyShape::Upright;
        upright.sizeX = upright.sizeY = 5 * mm;
        upright.height = 8 * mm;
        led.bodies = {upright};
        QCOMPARE(leadSolids(led).size(), 0);
        upright.raised = mm;
        led.bodies = {upright};
        QCOMPARE(leadSolids(led).size(), 2);
        // The hole of a screw has no lead; without a body nothing has.
        led.pads.append(pad(QString(), 0, 3 * mm));
        QCOMPARE(leadSolids(led).size(), 2);
        led.bodies.clear();
        QCOMPARE(leadSolids(led).size(), 0);

        // A resistor of three pieces: each lead goes into the end nearest
        // it, at the height of the ends' axis, never into the middle.
        Body end = lying;
        end.sizeX = mm;
        end.sizeY = 2 * mm;
        end.across = true;
        Body leftEnd = end;
        leftEnd.offset = Point{-2 * mm, 0};
        Body rightEnd = end;
        rightEnd.offset = Point{2 * mm, 0};
        Body middle = lying;
        middle.sizeX = 3 * mm;
        middle.sizeY = mm;
        middle.raised = mm;
        resistor.bodies = {middle, leftEnd, rightEnd};
        double nearest = 1e9;
        high = 0;
        for (const QList<SolidFace> &piece : leadSolids(resistor)) {
            for (const SolidFace &face : piece) {
                for (const Point3 &corner : face.corners) {
                    high = std::max(high, corner.z);
                    nearest = std::min(nearest, std::abs(corner.x));
                }
            }
        }
        // The ends' axis 1.5 mm high; no lead reaches the middle piece
        // (1.5 mm each way from the middle).
        QVERIFY(std::abs(high - (1.5 + 0.375)) < 0.01);
        QVERIFY(nearest > 1.5);

        // A standing resistor over one of its two pads: the other lead comes
        // out of its top, over it, and down to its pad.
        Footprint standing;
        standing.pads = {pad(QStringLiteral("1"), -mm, mm), pad(QStringLiteral("2"), 2 * mm, mm)};
        Body tall;
        tall.shape = BodyShape::Upright;
        tall.sizeX = tall.sizeY = 2 * mm;
        tall.height = 6 * mm;
        tall.raised = mm / 2;
        tall.offset = Point{-mm, 0};
        standing.bodies = {tall};
        high = 0;
        for (const QList<SolidFace> &piece : leadSolids(standing)) {
            for (const SolidFace &face : piece) {
                for (const Point3 &corner : face.corners)
                    high = std::max(high, corner.z);
            }
        }
        QVERIFY(high > 6.5);
        // With a third pad, as a TO-92, the leads go in from below.
        standing.pads.append(pad(QStringLiteral("3"), -4 * mm, mm));
        high = 0;
        for (const QList<SolidFace> &piece : leadSolids(standing)) {
            for (const SolidFace &face : piece) {
                for (const Point3 &corner : face.corners)
                    high = std::max(high, corner.z);
            }
        }
        QVERIFY(high < 6.5);
    }

    // Touching pieces are painted the far one first, though the middle of a
    // tall one behind is nearer the viewer than that of a low one in front.
    void aTallPieceBehindIsPaintedFirst()
    {
        Footprint footprint;
        Body low;
        low.shape = BodyShape::Box;
        low.sizeX = 10000000;
        low.sizeY = 3000000;
        low.height = 3000000;
        low.offset = Point{0, 1500000};
        low.color = QStringLiteral("#c03030");
        Body tall = low;
        tall.sizeY = 1000000;
        tall.height = 10000000;
        tall.offset = Point{0, -500000};
        tall.color = QStringLiteral("#b4b4b4");
        footprint.bodies = {low, tall};
        const QList<SolidFace> faces = footprintFaces(footprint);
        qsizetype firstLow = -1;
        qsizetype firstTall = -1;
        for (qsizetype i = 0; i < faces.size(); ++i) {
            if (firstLow < 0 && faces.at(i).color == QColor(low.color))
                firstLow = i;
            if (firstTall < 0 && faces.at(i).color == QColor(tall.color))
                firstTall = i;
        }
        QVERIFY(firstLow >= 0 && firstTall >= 0);
        QVERIFY(firstTall < firstLow);
    }

    // A cone, cut or not, and a dome show a side to the viewer, stand on
    // their plan and reach their top.
    void conesAndDomes()
    {
        const QList<SolidFace> cut = coneFaces(QRectF(0, 0, 4, 4), 1, 5, 2, Qt::black);
        // The side in pieces, the top and the bottom.
        QCOMPARE(cut.size(), 34);
        const QList<SolidFace> pointed = coneFaces(QRectF(0, 0, 4, 4), 1, 5, 0, Qt::black);
        QCOMPARE(pointed.size(), 33);
        const QList<SolidFace> dome = domeFaces(QRectF(0, 0, 4, 4), 1, 3, Qt::black);
        const QList<QList<SolidFace>> solids = {cut, pointed, dome};
        for (int i = 0; i < solids.size(); ++i) {
            const QList<SolidFace> &solid = solids.at(i);
            QVERIFY(seen(solid) > 0);
            double low = 1e9;
            double top = -1e9;
            for (const SolidFace &face : solid) {
                for (const Point3 &corner : face.corners) {
                    low = std::min(low, corner.z);
                    top = std::max(top, corner.z);
                    QVERIFY(std::hypot(corner.x - 2, corner.y - 2) <= 2 + 1e-9);
                }
            }
            QVERIFY(std::abs(low - 1) < 1e-9);
            QVERIFY(std::abs(top - (i == 2 ? 3 : 5)) < 1e-9);
        }
        // A lying disc across: its axis along the shorter side.
        const QList<SolidFace> disc = lyingFaces(QRectF(0, 0, 1, 4), 0, Qt::black, true);
        double top = 0;
        double farX = 0;
        for (const SolidFace &face : disc) {
            for (const Point3 &corner : face.corners) {
                top = std::max(top, corner.z);
                farX = std::max(farX, corner.x);
            }
        }
        QVERIFY(std::abs(top - 4) < 1e-9);
        QVERIFY(std::abs(farX - 1) < 1e-9);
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
            footprint.bodies = {body};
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
        // The bare board has neither, and is as large.
        BoardView bare;
        bare.bare = true;
        QVERIFY(!hasColor(painted(bare), false));
        QVERIFY(!hasColor(painted(bare), true));
        QCOMPARE(board3dActualZoom(design, bare, QRectF(0, 0, 300, 240), 4),
                 board3dActualZoom(design, BoardView(), QRectF(0, 0, 300, 240), 4));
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

        // Fitted as seen: what is drawn fills a wide target across its
        // height or its width, in its middle, larger than the ball fitted.
        const QRectF wide(0, 0, 600, 240);
        const Board3dFit fitted = board3dFit(design, view, wide);
        QVERIFY(fitted.zoom > 1);
        QImage image(600, 240, QImage::Format_RGB32);
        image.fill(Qt::black);
        {
            QPainter painter(&image);
            paintBoard3d(painter, design, {}, view, wide, fitted.zoom, fitted.pan);
        }
        int left = image.width();
        int right = -1;
        int top = image.height();
        int bottom = -1;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                if (image.pixelColor(x, y) == QColor(Qt::black))
                    continue;
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
        QVERIFY(right > left && bottom > top);
        QVERIFY(bottom - top > 0.85 * image.height() || right - left > 0.85 * image.width());
        QVERIFY(std::abs((left + right) / 2.0 - image.width() / 2.0) < 10);
        QVERIFY(std::abs((top + bottom) / 2.0 - image.height() / 2.0) < 10);

        // What was painted tells what is under a point: the red part where
        // it is drawn red, nothing off the board.
        design.board.placements[0].id = newObjectId();
        Board3dHits hits;
        image.fill(Qt::black);
        {
            QPainter painter(&image);
            paintBoard3d(painter, design, {}, view, wide, fitted.zoom, fitted.pan, &hits);
        }
        // The middle one of the red pixels, away from the edges smoothed.
        QList<QPoint> reds;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor color = image.pixelColor(x, y);
                if (color.red() > 2 * std::max(color.blue(), color.green()) + 20)
                    reds.append(QPoint(x, y));
            }
        }
        QVERIFY(!reds.isEmpty());
        QCOMPARE(hits.placementAt(QPointF(reds.at(reds.size() / 2)) + QPointF(0.5, 0.5)),
                 design.board.placements.at(0).id);
        QVERIFY(hits.placementAt(QPointF(0.5, 0.5)).isNull());
    }

    // Under a part on the top its leads through the board are soldered: seen
    // from below, and only there. A screw's hole, a surface pad, a footprint
    // without a body and a bare board have no solder.
    void leadsAreSolderedOnTheOtherSide()
    {
        Design design;
        const Coord mm = 1000000;
        for (const Point &at : {Point{0, 0}, Point{40 * mm, 0}, Point{40 * mm, 30 * mm},
                                Point{0, 30 * mm}})
            design.board.outline.append(OutlineCorner{at, 0});
        Footprint footprint;
        Pad pad;
        pad.number = QStringLiteral("1");
        pad.sizeX = pad.sizeY = 2 * mm;
        pad.hole = mm;
        footprint.pads = {pad};
        Body body;
        body.shape = BodyShape::Box;
        body.sizeX = body.sizeY = 8 * mm;
        body.height = 4 * mm;
        body.color = QStringLiteral("#d02020");
        footprint.bodies = {body};
        Placement placement;
        placement.id = newObjectId();
        placement.footprint = QStringLiteral("fp");
        placement.at = Point{20 * mm, 15 * mm};
        design.board.placements = {placement};
        // How many faces on the side seen from below are drawn.
        const auto below = [&design](const Footprint &used, bool bare) {
            design.library.footprints.insert(QStringLiteral("fp"), used);
            BoardView view;
            view.tilt = -ISOMETRIC_TILT;
            view.bare = bare;
            QImage image(300, 240, QImage::Format_RGB32);
            QPainter painter(&image);
            Board3dHits hits;
            paintBoard3d(painter, design, {}, view, QRectF(0, 0, 300, 240), 1, QPointF(), &hits);
            return hits.faces.size();
        };
        QVERIFY(below(footprint, false) > 0);
        QCOMPARE(below(footprint, true), 0);
        Footprint screw = footprint;
        screw.pads[0].number.clear();
        QCOMPARE(below(screw, false), 0);
        Footprint surface = footprint;
        surface.pads[0].hole = 0;
        surface.pads[0].layers = PadLayers::Front;
        QCOMPARE(below(surface, false), 0);
        Footprint bodiless = footprint;
        bodiless.bodies.clear();
        QCOMPARE(below(bodiless, false), 0);
        // A wire link on the top is soldered at both its ends.
        design.board.placements.clear();
        WireLink link;
        link.from = Point{10 * mm, 15 * mm};
        link.to = Point{20 * mm, 15 * mm};
        link.size = 2 * mm;
        link.drill = mm;
        design.board.links = {link};
        QVERIFY(below(footprint, false) > 0);
    }

    // A tall part behind a low one is painted first, though its middle,
    // high up, is nearer the viewer than the low one's.
    void aTallPartBehindALowOneIsPaintedFirst()
    {
        Design design;
        const Coord mm = 1000000;
        for (const Point &at : {Point{0, 0}, Point{40 * mm, 0}, Point{40 * mm, 40 * mm},
                                Point{0, 40 * mm}})
            design.board.outline.append(OutlineCorner{at, 0});
        Footprint tall;
        Body can;
        can.shape = BodyShape::Upright;
        can.sizeX = can.sizeY = 10 * mm;
        can.height = 30 * mm;
        tall.bodies = {can};
        Footprint low;
        Body resistor;
        resistor.shape = BodyShape::Lying;
        resistor.sizeX = 8 * mm;
        resistor.sizeY = 2 * mm;
        resistor.height = 2 * mm;
        low.bodies = {resistor};
        design.library.footprints.insert(QStringLiteral("tall"), tall);
        design.library.footprints.insert(QStringLiteral("low"), low);
        // The viewer stands towards +X and +Y: the low one is in front.
        Placement behind;
        behind.id = newObjectId();
        behind.footprint = QStringLiteral("tall");
        behind.at = Point{14 * mm, 14 * mm};
        Placement front;
        front.id = newObjectId();
        front.footprint = QStringLiteral("low");
        front.at = Point{16 * mm, 21 * mm};
        design.board.placements = {behind, front};
        Board3dHits hits;
        QImage image(300, 300, QImage::Format_RGB32);
        {
            QPainter painter(&image);
            paintBoard3d(painter, design, {}, BoardView(), QRectF(0, 0, 300, 300), 1, QPointF(),
                         &hits);
        }
        QVERIFY(hits.placements.contains(behind.id) && hits.placements.contains(front.id));
        QVERIFY(hits.placements.lastIndexOf(behind.id) < hits.placements.indexOf(front.id));
    }
};

QTEST_GUILESS_MAIN(TestIsometric)
#include "test_isometric.moc"
