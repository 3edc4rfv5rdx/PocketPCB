#include "channels.h"

#include "project.h"

#include <QtTest>

using namespace ppcb;

namespace {

ObjectId addPart(Design &design, const QString &part, const QMap<QString, QString> &nets)
{
    Component component;
    component.id = newObjectId();
    component.part = part;
    component.footprint = part;
    design.schematic.sheets[0].components.append(component);
    Placement placement;
    placement.id = newObjectId();
    placement.component = component.id;
    placement.footprint = part;
    placement.padNets = nets;
    design.board.placements.append(placement);
    return placement.id;
}

// A channel: a transistor, a resistor to its gate and a pad at its drain,
// the source on the ground; the nets named after 'name'.
QList<ObjectId> addChannel(Design &design, const QString &name)
{
    const QString gate = name + QStringLiteral("g");
    const QString drain = name + QStringLiteral("d");
    return {addPart(design, QStringLiteral("fet"),
                    {{QStringLiteral("1"), gate},
                     {QStringLiteral("2"), drain},
                     {QStringLiteral("3"), QStringLiteral("GND")}}),
            addPart(design, QStringLiteral("res"),
                    {{QStringLiteral("1"), gate}, {QStringLiteral("2"), name}}),
            addPart(design, QStringLiteral("pad"), {{QStringLiteral("1"), drain}})};
}

} // namespace

class TestChannels : public QObject
{
    Q_OBJECT

private slots:
    // Three channels are found whole, the parts alike at one index.
    void findsTheChannels()
    {
        Design design = newDesign(QStringLiteral("t"));
        QList<QList<ObjectId>> added;
        for (const QString &name :
             {QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c")})
            added.append(addChannel(design, name));
        const QList<Channels> found = repeatedChannels(design);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().channels.size(), 3);
        for (const QList<ObjectId> &channel : found.first().channels)
            QCOMPARE(channel.size(), 3);
        for (int part = 0; part < 3; ++part) {
            const int kind = int(added.at(0).indexOf(found.first().channels.at(0).at(part)));
            QVERIFY(kind >= 0);
            for (int c = 1; c < 3; ++c)
                QCOMPARE(int(added.at(c).indexOf(found.first().channels.at(c).at(part))), kind);
        }
    }

    // One channel is no repeated circuit, nor are parts that share only the
    // ground.
    void nothingRepeated()
    {
        Design design = newDesign(QStringLiteral("t"));
        addChannel(design, QStringLiteral("a"));
        for (int i = 0; i < 4; ++i)
            addPart(design, QStringLiteral("res"),
                    {{QStringLiteral("1"), QStringLiteral("GND")},
                     {QStringLiteral("2"), QStringLiteral("n%1").arg(i)}});
        QVERIFY(repeatedChannels(design).isEmpty());
    }

    // Of two parts alike on a net neither belongs to the channel: which of
    // them goes with the other channel's is not told.
    void oneOfSeveralIsLeftOut()
    {
        Design design = newDesign(QStringLiteral("t"));
        for (const QString &name : {QStringLiteral("a"), QStringLiteral("b")}) {
            addChannel(design, name);
            for (int i = 0; i < 2; ++i)
                addPart(design, QStringLiteral("cap"),
                        {{QStringLiteral("1"), name},
                         {QStringLiteral("2"), QStringLiteral("GND")}});
        }
        const QList<Channels> found = repeatedChannels(design);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().channels.first().size(), 3);
    }

    // Many parts alike that are no circuit, alone or two by two, are told so
    // at once: as a search through each three of them it would take minutes.
    void manyAlikeTakeNoTime()
    {
        Design design = newDesign(QStringLiteral("t"));
        const QString ground = QStringLiteral("GND");
        for (int i = 0; i < 200; ++i) {
            const QString net = QStringLiteral("n%1").arg(i);
            addPart(design, QStringLiteral("res"),
                    {{QStringLiteral("1"), ground}, {QStringLiteral("2"), net}});
            addPart(design, QStringLiteral("cap"),
                    {{QStringLiteral("1"), ground}, {QStringLiteral("2"), net + QLatin1Char('c')}});
            addPart(design, QStringLiteral("led"),
                    {{QStringLiteral("1"), ground}, {QStringLiteral("2"), net + QLatin1Char('c')}});
        }
        QElapsedTimer clock;
        clock.start();
        QVERIFY(repeatedChannels(design).isEmpty());
        QVERIFY2(clock.elapsed() < 10000, qPrintable(QString::number(clock.elapsed())));
        // With channels among them, these are still found.
        addChannel(design, QStringLiteral("a"));
        addChannel(design, QStringLiteral("b"));
        const QList<Channels> found = repeatedChannels(design);
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().channels.size(), 2);
        QCOMPARE(found.first().channels.first().size(), 3);
    }

    // A long chain of parts alike, where each reaches all the others, takes
    // long: a stop is heeded on the way.
    void aStopIsHeeded()
    {
        Design design = newDesign(QStringLiteral("t"));
        for (int i = 0; i < 60; ++i)
            addPart(design, QStringLiteral("res"),
                    {{QStringLiteral("1"), QStringLiteral("n%1").arg(i)},
                     {QStringLiteral("2"), QStringLiteral("n%1").arg(i + 1)}});
        int asked = 0;
        const QList<Channels> found = repeatedChannels(design, [&asked] {
            ++asked;
            return false;
        });
        QCOMPARE(asked, 1);
        QVERIFY(found.isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestChannels)
#include "test_channels.moc"
