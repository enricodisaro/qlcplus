/*
  Q Light Controller Plus - Test Unit
  padcolors_test.cpp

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

#include "padcolors_test.h"
#include "inputoutputmap.h"
#include "qlcinputprofile.h"
#include "qlcinputchannel.h"
#include "qlcinputsource.h"
#include "qlcioplugin.h"
#include "padcolors.h"
#include "vctestenv.h"
#include "universe.h"
#include "vcbutton.h"
#include "vcframe.h"
#include "vcpage.h"

#define MK2     QStringLiteral("Akai-APCMini-mk2.qxi")
#define MK1     QStringLiteral("Akai-APCMini.qxi")
#define APC40   QStringLiteral("Akai-APC40-mkII.qxi")
#define LPMK2   QStringLiteral("Novation-LaunchpadMK2.qxi")
#define LPMK3   QStringLiteral("Novation-LaunchPadMiniMK3.qxi")

/* Values of the APC Mini mk2 */
#define MK2_RED     10
#define MK2_GREEN   42
#define MK2_OFF     1
#define MK2_SOLID   6
#define MK2_PULSE   7
#define MK2_BLINK   11

/** A controller that remembers the state of its pads */
class PadPlugin final : public QLCIOPlugin
{
public:
    struct Pad { int value; int params; };

    void init() override { }
    QString name() const override { return "Pads"; }
    int capabilities() const override { return Input | Output | Feedback; }
    QString pluginInfo() const override { return QString(); }
    QStringList inputs() override { return QStringList("Pads"); }
    QStringList outputs() override { return QStringList("Pads"); }

    bool openInput(quint32, quint32) override { return true; }
    bool openOutput(quint32, quint32) override { return true; }

    void sendFeedBack(quint32, quint32, quint32 channel, uchar value, const QVariant &params) override
    {
        m_pads[channel] = { value, params.toInt() };
        m_messages++;
    }

    QMap<quint32, Pad> m_pads;
    int m_messages = 0;
};

#define COMPARE_PAD(channel, val, par) \
    do { \
        QVERIFY(m_plugin->m_pads.contains(channel)); \
        QCOMPARE(m_plugin->m_pads[channel].value, int(val)); \
        QCOMPARE(m_plugin->m_pads[channel].params, int(par)); \
    } while (false)

static QLCInputProfile *loadProfile(const QString &name)
{
    return QLCInputProfile::loader(QString("%1/%2").arg(INPUT_PROFILES_DIR).arg(name));
}

void PadColors_Test::init()
{
    m_env = new VCTestEnv();
    m_plugin = new PadPlugin();
    m_profile = nullptr;
}

void PadColors_Test::cleanup()
{
    delete m_env;
    delete m_plugin;
    delete m_profile;
}

void PadColors_Test::patch(const QString &profileName)
{
    m_profile = loadProfile(profileName);
    QVERIFY(m_profile != nullptr);

    InputOutputMap *ioMap = m_env->doc()->inputOutputMap();
    if (ioMap->universesCount() == 0)
        ioMap->addUniverse();
    Universe *universe = ioMap->universes().first();
    QVERIFY(universe->setInputPatch(m_plugin, 0, m_profile));
    QVERIFY(universe->setFeedbackPatch(m_plugin, 0));
}

VCButton *PadColors_Test::addButton(VCFrame *parent, quint32 channel, const QColor &color)
{
    VCButton *button = qobject_cast<VCButton *>(parent->addWidget(nullptr, "Button", QPoint()));
    QSharedPointer<QLCInputSource> source(new QLCInputSource(0, channel));
    source->setID(0);
    source->setPage(button->page());
    button->addInputSource(source);
    button->setBackgroundColor(color);
    return button;
}

/****************************************************************************
 * Input profiles
 ****************************************************************************/

void PadColors_Test::supportedChannels_data()
{
    QTest::addColumn<QString>("profileName");
    QTest::addColumn<int>("supported");

    // the buttons around the grid of the mk2 have a single color LED
    QTest::newRow("APC Mini mk2") << MK2 << 64;
    // the 40 clip buttons, and another one lit with a color of the table
    QTest::newRow("APC40 mkII") << APC40 << 41;
    QTest::newRow("Launchpad MK2") << LPMK2 << 78;
}

void PadColors_Test::supportedChannels()
{
    QFETCH(QString, profileName);
    QFETCH(int, supported);

    QScopedPointer<QLCInputProfile> profile(loadProfile(profileName));
    QVERIFY(profile.isNull() == false);

    int count = 0;
    for (QLCInputChannel *channel : profile->channels())
        if (PadColors::isSupported(profile.data(), channel))
            count++;
    QCOMPARE(count, supported);

    QVERIFY(PadColors::isSupported(nullptr, nullptr) == false);

    // no color table
    QScopedPointer<QLCInputProfile> generic(loadProfile("Generic-MIDI.qxi"));
    QVERIFY(generic.isNull() == false);
    for (QLCInputChannel *channel : generic->channels())
        QVERIFY(PadColors::isSupported(generic.data(), channel) == false);
}

void PadColors_Test::colors_data()
{
    QTest::addColumn<QString>("profileName");
    QTest::addColumn<QColor>("color");
    QTest::addColumn<QColor>("expected");

    QTest::newRow("mk2 red") << MK2 << QColor(Qt::red) << QColor("#ff0000");
    QTest::newRow("mk2 almost red") << MK2 << QColor("#fa0405") << QColor("#ff0000");
    QTest::newRow("mk2 blue") << MK2 << QColor(Qt::blue) << QColor("#0000ff");
    QTest::newRow("mk2 white") << MK2 << QColor(Qt::white) << QColor("#ffffff");
    QTest::newRow("mk2 black") << MK2 << QColor(Qt::black) << QColor("#000000");
    QTest::newRow("Launchpad green") << LPMK2 << QColor(Qt::green) << QColor("#00ff00");
    QTest::newRow("mk1 yellow") << MK1 << QColor("#ffe010") << QColor("#ffff00");
}

void PadColors_Test::colors()
{
    QFETCH(QString, profileName);
    QFETCH(QColor, color);
    QFETCH(QColor, expected);

    QScopedPointer<QLCInputProfile> profile(loadProfile(profileName));
    QVERIFY(profile.isNull() == false);
    QLCInputChannel *channel = nullptr;
    for (QLCInputChannel *ch : profile->channels())
        if (channel == nullptr && PadColors::isSupported(profile.data(), ch))
            channel = ch;
    QVERIFY(channel != nullptr);

    PadColors::Feedback fb = PadColors::feedback(profile.data(), channel, color,
                                                 PadColors::Inactive, PadColors::Blinking);
    // black is sent as 1, see PadColors::feedback()
    if (expected == QColor(Qt::black))
        QCOMPARE(fb.value, uchar(1));
    else
        QCOMPARE(profile->colorTable().value(fb.value).second, expected);
}

void PadColors_Test::effects()
{
    {
        QScopedPointer<QLCInputProfile> mk2(loadProfile(MK2));
        QLCInputChannel *pad = mk2->channel(128);
        auto params = [&](PadColors::PadState state, PadColors::Effect effect)
        {
            return PadColors::feedback(mk2.data(), pad, Qt::red, state, effect).params.toInt();
        };
        auto value = [&](PadColors::PadState state, PadColors::Effect effect)
        {
            return int(PadColors::feedback(mk2.data(), pad, Qt::red, state, effect).value);
        };

        QCOMPARE(params(PadColors::Inactive, PadColors::Blinking), MK2_SOLID);
        QCOMPARE(params(PadColors::Active, PadColors::Blinking), MK2_BLINK);
        QCOMPARE(params(PadColors::Monitoring, PadColors::Blinking), MK2_PULSE);
        QCOMPARE(params(PadColors::Active, PadColors::Pulsing), MK2_PULSE);
        QCOMPARE(value(PadColors::Active, PadColors::Blinking), MK2_RED);
        QCOMPARE(value(PadColors::Off, PadColors::Blinking), MK2_OFF);

        QCOMPARE(params(PadColors::Active, PadColors::Steady), MK2_SOLID);
        QCOMPARE(value(PadColors::Active, PadColors::Steady), MK2_RED);
        QCOMPARE(mk2->colorTable().value(uchar(value(PadColors::Inactive, PadColors::Steady))).first,
                 QString("Medium red"));
    }

    {
        QScopedPointer<QLCInputProfile> launchpad(loadProfile(LPMK3));
        QLCInputChannel *pad = launchpad->channels().first();
        QCOMPARE(PadColors::feedback(launchpad.data(), pad, Qt::red, PadColors::Active,
                                     PadColors::Blinking).params.toInt(), 1);
        QCOMPARE(PadColors::feedback(launchpad.data(), pad, Qt::red, PadColors::Active,
                                     PadColors::Pulsing).params.toInt(), 2);
    }

    {
        // no animation channels, but some colors blink by themselves
        QScopedPointer<QLCInputProfile> mk1(loadProfile(MK1));
        QLCInputChannel *pad = nullptr;
        for (QLCInputChannel *ch : mk1->channels())
            if (pad == nullptr && ch->type() == QLCInputChannel::Button)
                pad = ch;
        auto label = [&](const QColor &color, PadColors::PadState state, PadColors::Effect effect)
        {
            uchar value = PadColors::feedback(mk1.data(), pad, color, state, effect).value;
            return value == 1 ? QString("Off") : mk1->colorTable().value(value).first;
        };
        QCOMPARE(label(Qt::red, PadColors::Inactive, PadColors::Blinking), QString("Red"));
        QCOMPARE(label(Qt::red, PadColors::Active, PadColors::Blinking), QString("Red Blinking"));

        // the only available shade of red is used for the active pads
        QCOMPARE(label(Qt::red, PadColors::Inactive, PadColors::Steady), QString("Off"));
        QCOMPARE(label(Qt::red, PadColors::Active, PadColors::Steady), QString("Red"));

        // it has no blue LEDs, but the pad must be lit anyway
        QVERIFY(label(Qt::blue, PadColors::Inactive, PadColors::Blinking) != "Off");
    }
}

/****************************************************************************
 * Virtual Console
 ****************************************************************************/

void PadColors_Test::button()
{
    patch(MK2);
    VCPage *page = m_env->vc()->page(0);
    VCButton *button = addButton(page, 128, Qt::red);
    COMPARE_PAD(128, MK2_RED, MK2_SOLID);

    button->setState(VCButton::Active);
    COMPARE_PAD(128, MK2_RED, MK2_BLINK);
    button->setState(VCButton::Monitoring);
    COMPARE_PAD(128, MK2_RED, MK2_PULSE);
    button->setState(VCButton::Inactive);
    COMPARE_PAD(128, MK2_RED, MK2_SOLID);

    button->setBackgroundColor(Qt::green);
    COMPARE_PAD(128, MK2_GREEN, MK2_SOLID);

    // a button on the single color LEDs keeps the values of the profile
    quint32 sideChannel = 0;
    QMapIterator<quint32, QLCInputChannel *> it(m_profile->channels());
    while (it.hasNext())
    {
        it.next();
        if (it.value()->type() == QLCInputChannel::Button && it.value()->upperValue() == 3)
            sideChannel = it.key();
    }
    VCButton *side = addButton(page, sideChannel, Qt::red);
    side->setState(VCButton::Active);
    QCOMPARE(m_plugin->m_pads[sideChannel].value, 3);

    // the pad goes off with the button
    m_env->vc()->deleteVCWidgets(QVariantList() << button->id());
    QTRY_COMPARE(m_plugin->m_pads[128].value, MK2_OFF);

    // a new project turns everything off
    addButton(page, 130, Qt::red);
    COMPARE_PAD(130, MK2_RED, MK2_SOLID);
    m_env->vc()->resetContents();
    QCOMPARE(m_plugin->m_pads[130].value, MK2_OFF);
}

void PadColors_Test::customFeedback()
{
    patch(MK2);
    VCButton *button = addButton(m_env->vc()->page(0), 128, Qt::red);

    // a color chosen by hand for the inactive state wins over the color of the button
    QVERIFY(button->updateInputSourceFeedbackValues(0, 128, MK2_GREEN, 24, 24));
    button->setState(VCButton::Active);
    QCOMPARE(m_plugin->m_pads[128].value, 24);
    button->setState(VCButton::Inactive);
    QCOMPARE(m_plugin->m_pads[128].value, MK2_GREEN);
}

void PadColors_Test::oldProjects()
{
    // The old versions of the wizard saved the color of the active button
    // only. The pads must be lit anyway, even when the button is inactive
    for (const QByteArray &feedback : { QByteArray("UpperValue=\"10\""),
                                        QByteArray("LowerValue=\"1\" UpperValue=\"106\" LowerParams=\"6\" UpperParams=\"6\""),
                                        QByteArray("LowerValue=\"0\" UpperValue=\"255\" MonitorValue=\"255\"") })
    {
        cleanup();
        init();
        patch(MK2);
        VCButton *button = qobject_cast<VCButton *>(m_env->vc()->page(0)->addWidget(nullptr, "Button", QPoint()));
        button->setBackgroundColor(Qt::red);

        VCXMLReader xml("<Input ID=\"0\" Universe=\"0\" Channel=\"128\" " + feedback + "/>");
        QVERIFY(button->loadXMLInputSource(xml.reader(), 0));
        QTRY_VERIFY(m_plugin->m_pads.contains(128));
        COMPARE_PAD(128, MK2_RED, MK2_SOLID);
        button->setState(VCButton::Active);
        COMPARE_PAD(128, MK2_RED, MK2_BLINK);
    }
}

void PadColors_Test::automaticFeedback()
{
    VirtualConsole *vc = m_env->vc();
    InputOutputMap *ioMap = m_env->doc()->inputOutputMap();
    addButton(vc->page(0), 128, Qt::red);
    QTRY_VERIFY(vc->padColorsStatus().contains("no input device"));

    // the plugin has to be known to the I/O map, to look for the output lines
    patch(MK2);
    Universe *universe = ioMap->universes().first();
    QTRY_VERIFY(vc->padColorsStatus().contains("1 pads"));

    // the user removes the feedback: tell what is missing
    universe->setFeedbackPatch(nullptr, QLCIOPlugin::invalidLine());
    QVERIFY(universe->feedbackPatch() == nullptr);
    QTRY_VERIFY(vc->padColorsStatus().contains("enable its feedback"));

    // no profile
    universe->setInputPatch(m_plugin, 0, nullptr);
    vc->schedulePadsRefresh();
    QTRY_VERIFY(vc->padColorsStatus().contains("choose its input profile"));
}

void PadColors_Test::pages()
{
    patch(MK2);
    VirtualConsole *vc = m_env->vc();
    VCButton *first = addButton(vc->page(0), 128, Qt::red);
    addButton(vc->page(0), 129, Qt::red);
    addButton(vc->page(1), 128, Qt::green);

    // the page that is not displayed doesn't steal the pads
    COMPARE_PAD(128, MK2_RED, MK2_SOLID);

    vc->setSelectedPage(1);
    QTRY_COMPARE(m_plugin->m_pads[128].value, MK2_GREEN);
    QTRY_COMPARE(m_plugin->m_pads[129].value, MK2_OFF);

    // not even when something happens there
    first->setState(VCButton::Active);
    COMPARE_PAD(128, MK2_GREEN, MK2_SOLID);

    vc->setSelectedPage(0);
    QTRY_COMPARE(m_plugin->m_pads[128].value, MK2_RED);
    COMPARE_PAD(128, MK2_RED, MK2_BLINK);
    COMPARE_PAD(129, MK2_RED, MK2_SOLID);
}

void PadColors_Test::framePages()
{
    patch(MK2);
    VCFrame *frame = qobject_cast<VCFrame *>(m_env->vc()->page(0)->addWidget(nullptr, "Frame", QPoint()));
    frame->setMultiPageMode(true);
    frame->setTotalPagesNumber(2);

    frame->setCurrentPage(1);
    addButton(frame, 128, Qt::green);
    frame->setCurrentPage(0);
    addButton(frame, 128, Qt::red);

    // a button nested in a frame that belongs to the first page
    VCFrame *solo = qobject_cast<VCFrame *>(frame->addWidget(nullptr, "Solo frame", QPoint()));
    addButton(solo, 129, Qt::red);
    COMPARE_PAD(128, MK2_RED, MK2_SOLID);
    COMPARE_PAD(129, MK2_RED, MK2_SOLID);

    frame->setCurrentPage(1);
    QTRY_COMPARE(m_plugin->m_pads[129].value, MK2_OFF);
    QCOMPARE(m_plugin->m_pads[128].value, MK2_GREEN);

    frame->setCurrentPage(0);
    QTRY_COMPARE(m_plugin->m_pads[129].value, MK2_RED);
    QCOMPARE(m_plugin->m_pads[128].value, MK2_RED);
}

void PadColors_Test::disabledColors()
{
    patch(MK2);
    VirtualConsole *vc = m_env->vc();
    addButton(vc->page(0), 128, Qt::red);

    vc->setPadColorsEnabled(false);
    // the lower value of the profile
    QTRY_COMPARE(m_plugin->m_pads[128].value, 1);

    vc->setPadColorsEnabled(true);
    QTRY_COMPARE(m_plugin->m_pads[128].value, MK2_RED);
}

void PadColors_Test::latePatch()
{
    // the project is ready, then the controller gets patched
    if (m_env->doc()->inputOutputMap()->universesCount() == 0)
        m_env->doc()->inputOutputMap()->addUniverse();
    addButton(m_env->vc()->page(0), 128, Qt::red);
    QTest::qWait(60);
    QVERIFY(m_plugin->m_pads.isEmpty());

    patch(MK2);
    QTRY_VERIFY(m_plugin->m_pads.contains(128));
    COMPARE_PAD(128, MK2_RED, MK2_SOLID);
}

void PadColors_Test::saveLoad()
{
    VirtualConsole *vc = m_env->vc();

    // nothing is saved with the default settings
    QVERIFY(vcSaveXML(vc).contains("PadColors") == false);

    vc->setPadColorsEffect(PadColors::Steady);
    vc->setPadColorsEnabled(false);
    const QByteArray data = vcSaveXML(vc);

    vc->resetContents();
    QCOMPARE(vc->padColorsEnabled(), true);
    QCOMPARE(vc->padColorsEffect(), int(PadColors::Blinking));

    vc->setPadColorsEffect(100);
    QCOMPARE(vc->padColorsEffect(), int(PadColors::Blinking));

    VCXMLReader xml(data);
    QVERIFY(vc->loadXML(xml.reader()));
    QCOMPARE(vc->padColorsEnabled(), false);
    QCOMPARE(vc->padColorsEffect(), int(PadColors::Steady));
}

QTEST_MAIN(PadColors_Test)
