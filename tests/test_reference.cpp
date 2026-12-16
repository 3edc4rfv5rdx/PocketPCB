#include "reference.h"
#include "smdreference.h"

#include <QtTest>

using namespace ppcb;

class TestReference : public QObject
{
    Q_OBJECT

private slots:
    void bandsBothWays()
    {
        // 4.7k: yellow, violet, red.
        QCOMPARE(resistorBands(4700, 2), std::optional<QList<int>>(QList<int>{4, 7, 2}));
        QCOMPARE(resistorBands(4700, 3), std::optional<QList<int>>(QList<int>{4, 7, 0, 1}));
        QCOMPARE(resistorBands(0.47, 2),
                 std::optional<QList<int>>(QList<int>{4, 7, BAND_SILVER}));
        QVERIFY(!resistorBands(4750, 2));
        QCOMPARE(bandsValue({4, 7}, 2), 4700.0);
        QCOMPARE(bandsValue({1, 0}, BAND_GOLD), 1.0);
    }

    void aResistorIsPaintedWithItsBands()
    {
        // Two digits and gold, or three and brown when two will not do.
        QCOMPARE(resistorColourBands(QStringLiteral("R5"), QStringLiteral("4k7")),
                 QList<int>({4, 7, 2, BAND_GOLD}));
        QCOMPARE(resistorColourBands(QStringLiteral("R12"), QStringLiteral("4.99k")),
                 QList<int>({4, 9, 9, 1, 1}));
        // Not a resistor, or no value.
        QVERIFY(resistorColourBands(QStringLiteral("C5"), QStringLiteral("4k7")).isEmpty());
        QVERIFY(resistorColourBands(QStringLiteral("RV1"), QStringLiteral("10k")).isEmpty());
        QVERIFY(resistorColourBands(QStringLiteral("R5"), QStringLiteral("DNP")).isEmpty());
        // The bands lie inside the body, apart, the tolerance one last.
        const QList<BandSpan> spans = bandSpans(5);
        QCOMPARE(spans.size(), 5);
        for (int i = 0; i < spans.size(); ++i) {
            QVERIFY(spans.at(i).from > 0 && spans.at(i).to < 1);
            if (i > 0)
                QVERIFY(spans.at(i).from > spans.at(i - 1).to);
        }
    }

    void smdCodes()
    {
        QCOMPARE(smdCode(4700, 3), QStringLiteral("472"));
        QCOMPARE(smdCode(4700, 4), QStringLiteral("4701"));
        QCOMPARE(smdCode(4.7, 3), QStringLiteral("4R7"));
        QCOMPARE(smdCode(0.47, 3), QStringLiteral("R47"));
        QCOMPARE(smdCode(10, 3), QStringLiteral("100"));
        QCOMPARE(smdCode(0, 3), QStringLiteral("000"));
        QVERIFY(smdCode(4750, 3).isEmpty());
        QCOMPARE(smdValue(QStringLiteral("472")), std::optional<double>(4700));
        QCOMPARE(smdValue(QStringLiteral("4r7")), std::optional<double>(4.7));
        QCOMPARE(smdValue(QStringLiteral("R47")), std::optional<double>(0.47));
        QVERIFY(!smdValue(QStringLiteral("47")));
        QVERIFY(!smdValue(QStringLiteral("4x7")));
    }

    void eia96Codes()
    {
        QCOMPARE(eia96Code(10000), QStringLiteral("01C"));
        QCOMPARE(eia96Code(4750), QStringLiteral("66B"));
        QVERIFY(eia96Code(4700).isEmpty());
        QCOMPARE(eia96Value(QStringLiteral("01C")), std::optional<double>(10000));
        QCOMPARE(eia96Value(QStringLiteral("66h")), std::optional<double>(4750));
        QVERIFY(!eia96Value(QStringLiteral("97A")));
    }

    void capacitorCodes()
    {
        QCOMPARE(capacitorCode(100e-9), QStringLiteral("104"));
        QCOMPARE(capacitorCode(4.7e-12), QStringLiteral("4R7"));
        QCOMPARE(capacitorCode(47e-12), QStringLiteral("470"));
        const std::optional<Marking> marking = capacitorValue(QStringLiteral("104K"));
        QVERIFY(marking);
        QVERIFY(qFuzzyCompare(marking->value, 100e-9));
        QCOMPARE(marking->tolerance, QStringLiteral("±10%"));
        QVERIFY(qFuzzyCompare(capacitorValue(QStringLiteral("479"))->value, 4.7e-12));
        QVERIFY(qFuzzyCompare(capacitorValue(QStringLiteral("47"))->value, 47e-12));
        QVERIFY(!capacitorValue(QStringLiteral("10x")));
    }

    // The letter before the code of a tantalum capacitor is its voltage.
    void capacitorVoltageLetters()
    {
        const std::optional<Marking> marking = capacitorValue(QStringLiteral("C107"));
        QVERIFY(marking);
        QVERIFY(qFuzzyCompare(marking->value, 100e-6));
        QCOMPARE(marking->volts, 16.0);
        QCOMPARE(capacitorValue(QStringLiteral("107"))->volts, 0.0);
        QVERIFY(!capacitorValue(QStringLiteral("Q107")));
    }

    void smdMarkingsAreFound()
    {
        QCOMPARE(smdMarkingsOf(QString()).size(), smdMarkings().size());
        // Two makers' parts of one code.
        QStringList parts;
        for (const SmdMarking &marking : smdMarkingsOf(QStringLiteral("1a")))
            parts.append(marking.part);
        QVERIFY(parts.contains(QStringLiteral("BC846A")));
        QVERIFY(parts.contains(QStringLiteral("MMBT3904")));
        // The maker's letter beside the code.
        for (const QString &text : {QStringLiteral("A7"), QStringLiteral("pA7"),
                                    QStringLiteral("A7W")}) {
            const QList<SmdMarking> found = smdMarkingsOf(text);
            QVERIFY2(!found.isEmpty(), qPrintable(text));
            QCOMPARE(found.first().part, QStringLiteral("BAV99"));
        }
        // A whole code is not read as a shorter one with a letter beside it (J3).
        QCOMPARE(smdMarkingsOf(QStringLiteral("J3Y")).size(), 1);
        // By the name of the part.
        QCOMPARE(smdMarkingsOf(QStringLiteral("2n7002")).size(), 2);
        QVERIFY(smdMarkingsOf(QStringLiteral("?")).isEmpty());
    }

    void inductorCodes()
    {
        QCOMPARE(inductorCode(100e-6), QStringLiteral("101"));
        QCOMPARE(inductorCode(4.7e-6), QStringLiteral("4R7"));
        QCOMPARE(inductorCode(0.47e-6), QStringLiteral("R47"));
        QCOMPARE(inductorCode(4.7e-9), QStringLiteral("4N7"));
        QCOMPARE(inductorCode(47e-9), QStringLiteral("47N"));
        QCOMPARE(inductorCode(10e-9), QStringLiteral("10N"));
        QCOMPARE(inductorCode(100e-9), QStringLiteral("R10"));
        QVERIFY(qFuzzyCompare(inductorValue(QStringLiteral("47N"))->value, 47e-9));
        const std::optional<Marking> marking = inductorValue(QStringLiteral("101K"));
        QVERIFY(marking);
        QVERIFY(qFuzzyCompare(marking->value, 100e-6));
        QCOMPARE(marking->tolerance, QStringLiteral("±10%"));
        QVERIFY(qFuzzyCompare(inductorValue(QStringLiteral("4n7"))->value, 4.7e-9));
        QVERIFY(qFuzzyCompare(inductorValue(QStringLiteral("4R7"))->value, 4.7e-6));
        QVERIFY(qFuzzyCompare(*parseValue(QStringLiteral("10uH")), 10e-6));
        QVERIFY(!inductorValue(QStringLiteral("1x1")));
    }

    void valuesWritten()
    {
        QCOMPARE(parseValue(QStringLiteral("4.7k")), std::optional<double>(4700));
        QCOMPARE(parseValue(QStringLiteral("4k7")), std::optional<double>(4700));
        QCOMPARE(parseValue(QStringLiteral("4.7 kΩ")), std::optional<double>(4700));
        QCOMPARE(parseValue(QStringLiteral("R47")), std::optional<double>(0.47));
        QCOMPARE(parseValue(QStringLiteral("470R")), std::optional<double>(470));
        QCOMPARE(parseValue(QStringLiteral("1M")), std::optional<double>(1e6));
        QVERIFY(qFuzzyCompare(*parseValue(QStringLiteral("100nF")), 100e-9));
        QVERIFY(qFuzzyCompare(*parseValue(QStringLiteral("2.2µ")), 2.2e-6));
        QVERIFY(!parseValue(QStringLiteral("4.7k7")));
        QVERIFY(!parseValue(QStringLiteral("abc")));
        QCOMPARE(formatValue(4700, QStringLiteral("Ω")), QStringLiteral("4.7 kΩ"));
        QCOMPARE(formatValue(100e-9, QStringLiteral("F")), QStringLiteral("100 nF"));
        QCOMPARE(formatValue(470, QStringLiteral("Ω")), QStringLiteral("470 Ω"));
        QCOMPARE(formatMicrofarads(100e-9), QStringLiteral("0.1 µF"));
        QCOMPARE(formatMicrofarads(4700e-12), QStringLiteral("0.0047 µF"));
        QCOMPARE(formatMicrofarads(4.7e-12), QStringLiteral("0.0000047 µF"));
        QCOMPARE(formatMicrofarads(470e-6), QStringLiteral("470 µF"));
    }
};

QTEST_GUILESS_MAIN(TestReference)
#include "test_reference.moc"
