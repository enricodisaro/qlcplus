/*
  Q Light Controller Plus
  colorchasebuilder_test.cpp

  Copyright (c) Massimo Callegari

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0.txt

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/

#include <QtTest>

#define private public
#define protected public
#include "universe.h"
#include "mastertimer.h"
#undef protected
#undef private
#include "colorchasebuilder_test.h"
#include "colorchasebuilder.h"
#include "inputoutputmap.h"
#include "qlcfixturemode.h"
#include "qlcfixturedef.h"
#include "qlccapability.h"
#include "fixturegroup.h"
#include "chaserstep.h"
#include "sequence.h"
#include "fixture.h"
#include "scene.h"
#include "doc.h"

typedef QList<QPair<QLCChannel::Group, QLCChannel::PrimaryColour>> Layout;

/** Add a fixture with the given channels */
static Fixture *addFixture(Doc *doc, const Layout &layout, int address)
{
    QLCFixtureDef *def = new QLCFixtureDef();
    def->setManufacturer("Test");
    def->setModel("Test");
    QLCFixtureMode *mode = new QLCFixtureMode(def);
    QLCFixtureHead head;
    for (int i = 0; i < layout.count(); i++)
    {
        QLCChannel *channel = new QLCChannel();
        channel->setName(QString::number(i));
        channel->setGroup(layout.at(i).first);
        channel->setColour(layout.at(i).second);
        if (layout.at(i).first == QLCChannel::Shutter)
        {
            channel->addCapability(new QLCCapability(0, 99, "Closed"));
            channel->addCapability(new QLCCapability(100, 199, "Open"));
        }
        def->addChannel(channel);
        mode->insertChannel(channel, i);
        head.addChannel(i);
    }
    mode->insertHead(-1, head);
    def->addMode(mode);

    Fixture *fixture = new Fixture(doc);
    fixture->setFixtureDefinition(def, mode);
    fixture->setAddress(address);
    doc->addFixture(fixture);
    return fixture;
}

static Layout rgbLayout()
{
    return { { QLCChannel::Intensity, QLCChannel::NoColour }, { QLCChannel::Intensity, QLCChannel::Red },
             { QLCChannel::Intensity, QLCChannel::Green }, { QLCChannel::Intensity, QLCChannel::Blue } };
}

/** Add $count RGB fixtures, placed right to left on the group grid */
static FixtureGroup *addRig(Doc *doc, int count, QList<quint32> &ids)
{
    FixtureGroup *group = new FixtureGroup(doc);
    group->setSize(QSize(count * 2, 1));
    for (int i = 0; i < count; i++)
    {
        Fixture *fixture = addFixture(doc, rgbLayout(), i * 4);
        ids.append(fixture->id());
        group->assignHead(QLCPoint((count - 1 - i) * 2, 0), GroupHead(fixture->id(), 0));
    }
    doc->addFixtureGroup(group);
    return group;
}

static int valueOf(const ChaserStep &step, quint32 fixture, quint32 channel)
{
    for (const SceneValue &value : step.values)
        if (value.fxi == fixture && value.channel == channel)
            return value.value;
    return -1;
}

void ColorChaseBuilder_Test::init()
{
    m_doc = new Doc(this);
}

void ColorChaseBuilder_Test::cleanup()
{
    delete m_doc;
}

void ColorChaseBuilder_Test::patterns_data()
{
    QTest::addColumn<int>("columns");
    QTest::addColumn<int>("rows");
    for (int columns : { 1, 2, 3, 4, 7, 8, 16 })
        for (int rows : { 1, 2, 3 })
            QTest::newRow(qPrintable(QString("%1x%2").arg(columns).arg(rows))) << columns << rows;
}

void ColorChaseBuilder_Test::patterns()
{
    QFETCH(int, columns);
    QFETCH(int, rows);

    for (int p = 0; p < ColorChaseBuilder::PatternCount; p++)
    {
        for (int t = 0; t < ColorChaseBuilder::ThemeCount; t++)
        {
            QList<ColorChaseBuilder::Frame> frames = ColorChaseBuilder::frames(
                        ColorChaseBuilder::Pattern(p), columns, rows, ColorChaseBuilder::Theme(t));
            QVERIFY(frames.count() >= 4);

            int total = 0;
            bool lit = false;
            QSet<QRgb> colors;
            for (const ColorChaseBuilder::Frame &frame : frames)
            {
                QCOMPARE(int(frame.cells.count()), columns * rows);
                QVERIFY(frame.duration >= 250);
                QVERIFY(frame.fade >= 0 && frame.fade <= frame.duration);
                total += frame.duration;
                for (const QColor &color : frame.cells)
                {
                    QVERIFY(color.isValid());
                    colors.insert(color.rgb());
                    lit |= color.value() > 200;
                }
            }
            QCOMPARE(total % 1000, 0);
            QVERIFY(lit);
            QVERIFY2(colors.count() >= 4, qPrintable(QString("pattern %1 theme %2").arg(p).arg(t)));
        }
    }
}

void ColorChaseBuilder_Test::themes()
{
    QCOMPARE(ColorChaseBuilder::themeColor(ColorChaseBuilder::Rainbow, 0), QColor(255, 0, 0));
    for (int t = 0; t < ColorChaseBuilder::ThemeCount; t++)
    {
        ColorChaseBuilder::Theme theme = ColorChaseBuilder::Theme(t);
        QCOMPARE(ColorChaseBuilder::themeColor(theme, 1.25), ColorChaseBuilder::themeColor(theme, 0.25));
        QCOMPARE(ColorChaseBuilder::themeColor(theme, -0.75), ColorChaseBuilder::themeColor(theme, 0.25));
    }
}

void ColorChaseBuilder_Test::rgbwFixtures()
{
    Layout layout = rgbLayout();
    layout << qMakePair(QLCChannel::Intensity, QLCChannel::White)
           << qMakePair(QLCChannel::Intensity, QLCChannel::Amber)
           << qMakePair(QLCChannel::Shutter, QLCChannel::NoColour);
    Fixture *fixture = addFixture(m_doc, layout, 0);

    ColorChaseBuilder builder(m_doc, FixtureGroup::invalidId(), { fixture->id() });
    QVERIFY(builder.isValid());

    quint32 sceneID = Function::invalidId();
    Sequence *sequence = builder.build(ColorChaseBuilder::Build, "Test", "Folder", &sceneID);
    QVERIFY(sequence != nullptr);
    QCOMPARE(sequence->boundSceneID(), sceneID);
    Scene *scene = qobject_cast<Scene *>(m_doc->function(sceneID));
    QVERIFY(scene != nullptr);
    QVERIFY(scene->isVisible() == false);

    bool white = false;
    for (const ChaserStep &step : sequence->steps())
    {
        QCOMPARE(int(step.values.count()), int(scene->values().count()));
        QCOMPARE(valueOf(step, fixture->id(), 0), 255); // dimmer
        QCOMPARE(valueOf(step, fixture->id(), 5), 0);   // amber
        QCOMPARE(valueOf(step, fixture->id(), 6), 149); // shutter open
        int r = valueOf(step, fixture->id(), 1), g = valueOf(step, fixture->id(), 2), b = valueOf(step, fixture->id(), 3);
        QCOMPARE(valueOf(step, fixture->id(), 4), qMin(r, qMin(g, b)));
        white |= r == 255 && g == 255 && b == 255;
    }
    QVERIFY(white);
}

void ColorChaseBuilder_Test::cmyFixtures()
{
    Layout layout = { { QLCChannel::Intensity, QLCChannel::NoColour }, { QLCChannel::Intensity, QLCChannel::Cyan },
                      { QLCChannel::Intensity, QLCChannel::Magenta }, { QLCChannel::Intensity, QLCChannel::Yellow } };
    Fixture *fixture = addFixture(m_doc, layout, 0);
    ColorChaseBuilder builder(m_doc, FixtureGroup::invalidId(), { fixture->id() });
    QVERIFY(builder.isValid());
    Sequence *sequence = builder.build(ColorChaseBuilder::Build, "Test", QString());
    // the first color of the rainbow is red
    QCOMPARE(valueOf(sequence->steps().first(), fixture->id(), 1), 0);
    QCOMPARE(valueOf(sequence->steps().first(), fixture->id(), 2), 255);
    QCOMPARE(valueOf(sequence->steps().first(), fixture->id(), 3), 255);
}

void ColorChaseBuilder_Test::noColorFixtures()
{
    Fixture *fixture = addFixture(m_doc, { { QLCChannel::Intensity, QLCChannel::NoColour } }, 0);
    int functions = m_doc->functions().count();
    ColorChaseBuilder builder(m_doc, FixtureGroup::invalidId(), { fixture->id() });
    QVERIFY(builder.isValid() == false);
    QVERIFY(builder.build(ColorChaseBuilder::Wave, "Test", QString()) == nullptr);

    ColorChaseBuilder empty(m_doc, FixtureGroup::invalidId(), QList<quint32>());
    QVERIFY(empty.isValid() == false);
    QCOMPARE(int(m_doc->functions().count()), functions);
}

void ColorChaseBuilder_Test::playback_data()
{
    QTest::addColumn<bool>("beats");
    QTest::newRow("time") << false;
    QTest::newRow("beats") << true;
}

void ColorChaseBuilder_Test::playback()
{
    QFETCH(bool, beats);

    QList<quint32> ids;
    FixtureGroup *group = addRig(m_doc, 6, ids);
    ColorChaseBuilder builder(m_doc, group->id(), ids);
    builder.setBeatSync(beats);
    // the empty columns of the grid are skipped
    QCOMPARE(builder.columns(), 6);
    QCOMPARE(builder.rows(), 1);

    MasterTimer *timer = m_doc->masterTimer();
    Universe *universe = m_doc->inputOutputMap()->universes().first();

    for (int p = 0; p < ColorChaseBuilder::PatternCount; p++)
    {
        Sequence *sequence = builder.build(ColorChaseBuilder::Pattern(p), QString::number(p), QString());
        QVERIFY(sequence != nullptr);
        QCOMPARE(sequence->tempoType(), beats ? Function::Beats : Function::Time);

        QSet<QByteArray> looks;
        QList<int> stepChanges;
        int lastStep = -1;
        sequence->start(timer, FunctionParent::master());
        if (beats)
            timer->syncBeats(this, 120, 0);
        QElapsedTimer clock;
        clock.start();
        for (int ms = 0; ms < 3000; ms += MasterTimer::tick())
        {
            // beats are generated in real time
            while (beats && clock.elapsed() < ms)
                QTest::qSleep(1);
            timer->timerTick();
            universe->processFaders(MasterTimer::tick());
            // after the fade of the first step, dimmers must be up with no dips
            if (ms > 600)
                QCOMPARE(int(uchar(universe->preGMValues().at(0))), 255);
            looks.insert(universe->preGMValues().left(24));
            if (sequence->currentStepIndex() != lastStep)
            {
                lastStep = sequence->currentStepIndex();
                stepChanges.append(lastStep);
            }
        }
        sequence->stop(FunctionParent::master());
        timer->timerTick();
        timer->releaseBeats(this);
        QVERIFY(sequence->isRunning() == false);

        QVERIFY2(stepChanges.count() >= 8, qPrintable(QString("pattern %1: %2").arg(p).arg(stepChanges.count())));
        QVERIFY2(looks.count() >= 5, qPrintable(QString("pattern %1: %2").arg(p).arg(looks.count())));
    }
}

void ColorChaseBuilder_Test::medley()
{
    QList<quint32> ids;
    FixtureGroup *group = addRig(m_doc, 4, ids);
    ColorChaseBuilder builder(m_doc, group->id(), ids);

    QVERIFY(builder.buildMedley(QList<quint32>(), "Medley", QString()) == nullptr);

    QList<quint32> chasers;
    for (int p = 0; p < ColorChaseBuilder::PatternCount; p++)
        chasers.append(builder.build(ColorChaseBuilder::Pattern(p), QString::number(p), QString())->id());
    Chaser *medley = builder.buildMedley(chasers, "Medley", QString());
    QVERIFY(medley != nullptr);
    QCOMPARE(medley->stepsCount(), int(ColorChaseBuilder::PatternCount));

    QSet<quint32> played;
    medley->start(m_doc->masterTimer(), FunctionParent::master());
    for (int ms = 0; ms < 25000; ms += MasterTimer::tick())
    {
        m_doc->masterTimer()->timerTick();
        int running = 0;
        for (quint32 id : chasers)
        {
            if (m_doc->function(id)->isRunning())
            {
                played.insert(id);
                running++;
            }
        }
        if (ms > 0)
            QCOMPARE(running, 1);
    }
    QCOMPARE(int(played.count()), int(ColorChaseBuilder::PatternCount));
    medley->stop(FunctionParent::master());
    m_doc->masterTimer()->timerTick();
    m_doc->masterTimer()->timerTick();
}

QTEST_GUILESS_MAIN(ColorChaseBuilder_Test)
