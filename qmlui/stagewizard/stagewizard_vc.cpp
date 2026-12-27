/*
  Q Light Controller Plus
  stagewizard_vc.cpp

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

#include "stagewizard.h"

#include <QtMath>

#include "doc.h"
#include "fixture.h"
#include "function.h"
#include "scene.h"
#include "qlcpalette.h"
#include "scenevalue.h"
#include "chaser.h"
#include "chaserstep.h"
#include "efx.h"
#include "collection.h"
#include "efxfixture.h"
#include "rgbmatrix.h"
#include "rgbalgorithm.h"
#include "fixturegroup.h"
#include "monitorproperties.h"
#include "qlccapability.h"
#include "qlcchannel.h"
#include "qlcfixturehead.h"
#include "qlcfixturemode.h"

#include "fixturemanager.h"
#include "functionmanager.h"
#include "virtualconsole/virtualconsole.h"
#include "virtualconsole/vcpage.h"
#include "virtualconsole/vcframe.h"
#include "virtualconsole/vcsoloframe.h"
#include "virtualconsole/vcbutton.h"
#include "virtualconsole/vcslider.h"
#include "virtualconsole/vccuelist.h"
#include "virtualconsole/vcxypad.h"
#include "colorchasebuilder.h"
#include "contextmanager.h"
#include "mainview3d.h"
#include "fixtureutils.h"
#include "inputoutputmap.h"
#include "outputpatch.h"
#include "inputpatch.h"
#include "qlcinputsource.h"
#include "qlcfixturedef.h"

#include <QtMath>
#include <QSet>
#include <QDebug>

// External control IDs of the widgets the wizard creates. These are #defined
// privately inside each widget's .cpp, so they're mirrored here.
static const quint8 kBtnPressureID  = 0;   // VCButton  – Pressure
static const quint8 kSliderLevelID  = 0;   // VCSlider  – Slider Control
static const quint8 kXYPadPanID     = 0;   // VCXYPad   – Pan / horizontal
static const quint8 kXYPadTiltID    = 2;   // VCXYPad   – Tilt / vertical

// Background of the buttons that don't have a color of their own. It is
// also the color of the controller pads bound to them.
static const QColor kColorMovement(0x20, 0x60, 0xFF);
static const QColor kColorChase(0xFF, 0x90, 0x00);
static const QColor kColorMatrix(0x00, 0xC0, 0xA0);
static const QColor kColorStrobe(0xA0, 0xA0, 0xFF);
static const QColor kColorShutter(0xD0, 0xD0, 0xD0);

// Layout metrics — pixelDensity units, matching the VC default drop sizes.
static const int kBtnW  = 17;   // all buttons: VC default square (pd * 17)
static const int kBtnH  = 17;
static const int kSlW   = 15;   // slider width (VC default)
static const int kHeaderH = 8;  // frame title-bar height (~listItemHeight in pd)
static const int kFrmPad = 4;
// Width the VC's right-hand editing panel takes off the visible page area,
// mirroring UISettings.sidePanelWidth (screenPixelDensity * scalingFactor * 50)
// plus a little for the page's vertical scroll bar.
static const int kSidePanelW = 54;

// ── Virtual Console layout ────────────────────────────────────────────────────

VCPage *StageWizard::pickTargetPage()
{
    int count = m_virtualConsole->pagesCount();

    // Reuse the first page that has no widgets yet
    for (int i = 0; i < count; i++)
    {
        VCPage *page = m_virtualConsole->page(i);
        if (page && page->children(false).isEmpty())
            return page;
    }

    // All existing pages are populated: append a fresh one
    m_virtualConsole->addPage(count);
    return m_virtualConsole->page(count);
}

void StageWizard::createVCLayout()
{
    VCPage *page = pickTargetPage();
    if (!page) return;

    int pd  = static_cast<int>(m_virtualConsole->pixelDensity());
    if (pd <= 0) pd = 1;

    const int btnW = kBtnW * pd;            // VC default square buttons
    const int btnH = kBtnH * pd;
    const int pad  = kFrmPad * pd;
    // Content must start below the title bar of a frame, else the first row is
    // drawn underneath it (children fill the whole frame, the header overlays them)
    const int contentTop = kHeaderH * pd + pad;

    // One section per group, all on the same VC page. "All Groups" comes first,
    // unless there is just one group, since it would be a copy of it.
    QList<const FixtureGroupEntry *> sections;
    for (const FixtureGroupEntry &grp : m_groups)
        if (grp.selected && !grp.fixtureIDs.isEmpty())
            sections.append(&grp);
    if (m_hasAllGroups && sections.count() > 1)
        sections.prepend(&m_allGroups);

    // The VC's right-hand editing panel overlays the page area. Reserve its
    // expanded width, so that everything stays visible with the panel open.
    const int pageRight = int(page->geometry().width()) - kSidePanelW * pd - pad;

    // The controls to bind to the external controller. The channels are handed
    // out at the end, when it's known how many controls there are.
    QList<VCWidget *> cueButtons;
    QList<CtrlSection> ctrlSections;
    QList<VCWidget *> intensityFaders;
    QList<VCWidget *> xyPads;

    auto addButton = [&](VCFrame *frame, const QRect &rect, const QString &caption,
                         quint32 functionID, const QColor &color) -> VCButton *
    {
        VCButton *btn = qobject_cast<VCButton *>(frame->addWidget(nullptr, "Button", rect.topLeft()));
        if (btn == nullptr)
            return nullptr;

        btn->setCaption(caption);
        btn->setGeometry(QRectF(rect));
        if (functionID != Function::invalidId())
            btn->setFunctionID(functionID);
        if (color.isValid())
        {
            btn->setBackgroundColor(color);
            btn->setForegroundColor(contrastingTextColor(color));
        }
        return btn;
    };

    // Places the frames from left to right, then on a new line
    // when the next one doesn't fit
    int frameX = pad, frameY = pad, lineH = 0;
    auto placeFrame = [&](VCFrame *frame, int width, int height)
    {
        if (frameX > pad && frameX + width > pageRight)
        {
            frameX = pad;
            frameY += lineH + pad;
            lineH = 0;
        }
        frame->setGeometry(QRectF(frameX, frameY, width, height));
        frameX += width + pad;
        lineH = qMax(lineH, height);
    };

    // ── General controls ────────────────────────────────────────────────────
    VCFrame *general = qobject_cast<VCFrame *>(page->addWidget(nullptr, "Frame", QPoint(pad, pad)));
    if (!general) return;
    general->setCaption(tr("Show"));
    {
        int x = pad;
        auto addCue = [&](const QString &caption, quint32 functionID, const QColor &color,
                          VCButton::ButtonAction action)
        {
            VCButton *btn = addButton(general, QRect(x, contentTop, btnW, btnH), caption, functionID, color);
            if (btn == nullptr)
                return;
            btn->setActionType(action);
            cueButtons.append(btn);
            x += btnW + pad;
        };
        auto findCue = [&](const QString &name) -> quint32
        {
            for (quint32 id : m_generatedFunctionIDs)
            {
                Function *f = m_doc->function(id);
                if (f && f->name() == name)
                    return id;
            }
            return Function::invalidId();
        };

        // A Blackout-action button drives the engine's blackout directly, so it
        // needs no scene behind it, and it kills everything
        addCue(tr("Blackout"), Function::invalidId(), QColor(0xC0, 0x10, 0x10), VCButton::Blackout);

        quint32 cueID = findCue(tr("Ambient Loop"));
        if (cueID != Function::invalidId())
            addCue(tr("Ambient"), cueID, kColorChase, VCButton::Toggle);
        cueID = findCue(tr("Blinder Flash"));
        if (cueID != Function::invalidId())
            addCue(tr("Blinder"), cueID, QColor(0xFF, 0xF0, 0xC0), VCButton::Flash);

        // leave some room for the caption, even with a single button
        const int width = qMax(x, pad + 2 * (btnW + pad));
        placeFrame(general, width, contentTop + btnH + pad);
    }

    // the general controls have a line of their own
    frameX = pad;
    frameY += lineH + pad;
    lineH = 0;

    // ── Sections ────────────────────────────────────────────────────────────
    // The layout is the same for all the groups:
    //   row 1 - Intensity fader (spans the row), then the color buttons, and the
    //           gobos beside them. Below the colors there are the shutter buttons
    //   row 2 - XY pad (spans the row), and a button for each effect
    for (const FixtureGroupEntry *grpPtr : sections)
    {
        const FixtureGroupEntry &grp = *grpPtr;
        VCFrame *frame = qobject_cast<VCFrame *>(page->addWidget(nullptr, "Frame", QPoint(frameX, frameY)));
        if (!frame)
            continue;
        frame->setCaption(grp.name);

        CtrlSection ctrlSection;

        // The functions of this group, compared by their exact folder: looking just for
        // the name would mix up groups like "Spots" and "Back Spots"
        const QString groupPath = wizardPath(grp.name) + "/";
        auto functionsIn = [&](const QString &folder) -> QList<Function *>
        {
            const QString path = groupPath + folder;
            QList<Function *> list;
            for (quint32 id : m_generatedFunctionIDs)
            {
                Function *f = m_doc->function(id);
                if (f && f->isVisible() &&
                    (f->path(true) == path || f->path(true).startsWith(path + "/")))
                        list.append(f);
            }
            return list;
        };
        auto shortName = [&](const Function *f) -> QString
        {
            const QString prefix = grp.name + QStringLiteral(" – ");
            return f->name().startsWith(prefix) ? f->name().mid(prefix.length()) : f->name();
        };

        // Functions which already have a button, or that don't need it
        QSet<quint32> usedIDs;

        const int usableRight = pageRight - pad * 2;
        int contentRight = pad;
        int row1Bottom = contentTop;
        int colStartX = pad;

        // ── Row 1: intensity ────────────────────────────────────────────────
        VCSlider *intensity = nullptr;
        const int sliderW = kSlW * pd;
        if (grp.hasDimmer || grp.hasRGB || grp.hasCMY)
        {
            intensity = qobject_cast<VCSlider *>(frame->addWidget(nullptr, "Slider", QPoint(pad, contentTop)));
            if (intensity)
            {
                intensity->setCaption(tr("Intensity"));
                colStartX = pad + sliderW + pad;
                row1Bottom = contentTop + btnH * 2 + pad;
                contentRight = pad + sliderW;

                QList<SceneValue> dimmers;
                for (quint32 fxID : grp.fixtureIDs)
                {
                    Fixture *fx = m_doc->fixture(fxID);
                    if (!fx) continue;
                    for (quint32 ch = 0; ch < fx->channels(); ++ch)
                    {
                        const QLCChannel *cc = fx->channel(ch);
                        if (cc && cc->group() == QLCChannel::Intensity && cc->colour() == QLCChannel::NoColour)
                            dimmers.append(SceneValue(fxID, ch));
                    }
                }

                if (dimmers.isEmpty())
                {
                    // RGB fixtures without a dimmer channel: there is nothing to
                    // set, so scale the functions started from this frame instead
                    intensity->setSliderMode(VCSlider::Submaster);
                    intensity->setValue(UCHAR_MAX);
                }
                else
                {
                    intensity->setSliderMode(VCSlider::Level);
                    for (const SceneValue &sv : dimmers)
                        intensity->addLevelChannel(sv.fxi, sv.channel);
                }
                intensityFaders.append(intensity);
            }
        }

        // ── Row 1: colors and gobos ─────────────────────────────────────────
        // Only one color at a time makes sense, so they live in a solo frame. The gobos
        // have their own one, since they can be combined with a color. The header is
        // hidden, so the children start from the top of the frame.
        int soloX = colStartX;
        int shutterY = contentTop;
        int shutterRight = usableRight;
        auto addSoloFrame = [&](const QList<Function *> &functions, const QString &caption, bool gobo)
        {
            if (functions.isEmpty())
                return;

            // A block about twice as wide as high is easier to read than a long line
            const int count = int(functions.count());
            const int fitting = qMax(1, (usableRight - soloX - pad * 2 + pad) / (btnW + pad));
            const int wanted = qMax(1, int(qCeil(qSqrt(qreal(count) * 2.0))));
            const int cols = qBound(1, qMin(fitting, wanted), count);
            const int rows = (count + cols - 1) / cols;
            const int soloW = cols * (btnW + pad) + pad;
            const int soloH = rows * (btnH + pad) + pad;

            // "Solo frame" is the key expected by VCWidget::stringToType()
            VCFrame *solo = qobject_cast<VCFrame *>(
                frame->addWidget(nullptr, "Solo frame", QPoint(soloX, contentTop)));
            if (!solo)
                return;
            solo->setCaption(caption);
            solo->setShowHeader(false);
            solo->setGeometry(QRectF(soloX, contentTop, soloW, soloH));

            for (int i = 0; i < count; i++)
            {
                Function *f = functions.at(i);
                const QRect rect(pad + (i % cols) * (btnW + pad), pad + (i / cols) * (btnH + pad), btnW, btnH);
                // Gobo pictures are dark lines on transparency: they need a white background
                VCButton *btn = addButton(solo, rect, shortName(f), f->id(),
                                          gobo ? QColor(Qt::white) : sceneColor(f->id()));
                if (!btn)
                    continue;

                if (gobo)
                {
                    const QString picture = goboPicture(f->id());
                    if (!picture.isEmpty())
                    {
                        btn->setBackgroundImage(picture);
                        btn->setCaption(QString());     // the picture is the label
                    }
                    ctrlSection.effects.append(btn);
                }
                else
                {
                    ctrlSection.colors.append(btn);
                }
                usedIDs.insert(f->id());
            }

            if (gobo && soloX > colStartX)
                shutterRight = soloX - pad;
            else
                shutterY = contentTop + soloH + pad;

            soloX += soloW + pad;
            contentRight = qMax(contentRight, soloX - pad);
            row1Bottom = qMax(row1Bottom, contentTop + soloH);
        };

        QList<Function *> colors, gobos;
        for (Function *f : functionsIn(tr("Colors")) + functionsIn(tr("Color Wheel")))
            if (f->type() == Function::SceneType)
                colors.append(f);
        for (Function *f : functionsIn(tr("Gobos")))
            if (f->type() == Function::SceneType)
                gobos.append(f);
        addSoloFrame(colors, tr("Colors"), false);
        addSoloFrame(gobos, tr("Gobos"), true);

        // ── Row 1: shutter ──────────────────────────────────────────────────
        int shutterX = colStartX;
        auto addShutter = [&](const QString &name, const QString &caption, const QColor &color)
        {
            for (Function *f : functionsIn(tr("Shutter")))
            {
                if (f->type() != Function::SceneType || f->name() != name)
                    continue;

                if (shutterX > colStartX && shutterX + btnW > shutterRight)
                {
                    shutterX = colStartX;
                    shutterY += btnH + pad;
                }
                VCButton *btn = addButton(frame, QRect(shutterX, shutterY, btnW, btnH), caption, f->id(), color);
                if (btn)
                    ctrlSection.effects.append(btn);
                usedIDs.insert(f->id());
                shutterX += btnW + pad;
                contentRight = qMax(contentRight, shutterX - pad);
                row1Bottom = qMax(row1Bottom, shutterY + btnH);
                return;
            }
        };
        // The names are built from the same strings used by generateGroupPalettes()
        addShutter(tr("%1 – Shutter Open").arg(grp.name), tr("Open"), kColorShutter);
        addShutter(tr("%1 – Strobe Slow").arg(grp.name), tr("Strobe Slow"), kColorStrobe);
        addShutter(tr("%1 – Strobe Fast").arg(grp.name), tr("Strobe Fast"), kColorStrobe);
        addShutter(tr("%1 – Lamp On").arg(grp.name), tr("Lamp On"), kColorShutter);

        // The fader is as high as the row
        if (intensity)
            intensity->setGeometry(QRectF(pad, contentTop, sliderW, row1Bottom - contentTop));

        // ── Row 2: XY pad ───────────────────────────────────────────────────
        const int row2Top = row1Bottom + pad;
        int contentBottom = row1Bottom;
        int effStartX = pad;
        if (grp.hasMovement)
        {
            const int size = btnH * 3 + pad * 2;   // three rows of buttons
            VCXYPad *xy = qobject_cast<VCXYPad *>(frame->addWidget(nullptr, "XYPad", QPoint(pad, row2Top)));
            if (xy)
            {
                xy->setCaption(tr("Position"));
                xy->setGeometry(QRectF(pad, row2Top, size, size));
                // addHead() is what actually puts a head under the control of the pad.
                // The group might also hold static fixtures, that don't belong there
                for (quint32 fxID : grp.fixtureIDs)
                {
                    Fixture *fx = m_doc->fixture(fxID);
                    if (!fx ||
                        (fx->channelNumber(QLCChannel::Pan, QLCChannel::MSB) == QLCChannel::invalid() &&
                         fx->channelNumber(QLCChannel::Tilt, QLCChannel::MSB) == QLCChannel::invalid()))
                            continue;
                    for (int head = 0; head < qMax(1, fx->heads()); ++head)
                        xy->addHead(static_cast<int>(fxID), head);
                }
                effStartX = pad + size + pad;
                contentRight = qMax(contentRight, pad + size);
                contentBottom = row2Top + size;
                xyPads.append(xy);
            }
        }

        // ── Row 2: effects ──────────────────────────────────────────────────
        // All the functions that can be started on their own. The scenes and the
        // movements which are just a step or a part of something else are left out
        QSet<quint32> parts;
        for (quint32 id : m_generatedFunctionIDs)
        {
            Function *f = m_doc->function(id);
            if (f && (f->type() == Function::ChaserType || f->type() == Function::CollectionType))
                for (quint32 partID : f->components())
                    parts.insert(partID);
        }

        QList<QPair<Function *, QColor>> effects;
        auto addEffect = [&](Function *f, const QColor &color)
        {
            if (usedIDs.contains(f->id()))
                return;
            usedIDs.insert(f->id());
            effects.append({ f, color });
        };

        // Movements first, since they are beside the XY pad. "Centre" is
        // a useful position even if it's also the base of some movements
        const QList<Function *> positions = functionsIn(tr("Positions"));
        for (Function *f : positions)
            if (f->name() == tr("%1 – Position %2").arg(grp.name).arg(tr("Centre")))
                addEffect(f, kColorMovement);
        for (Function *f : positions)
            if (parts.contains(f->id()) == false)
                addEffect(f, kColorMovement);
        const QList<Function *> others = functionsIn(tr("Effects"));
        for (Function *f : others)
            if (f->type() == Function::CollectionType ||
                (f->type() == Function::EFXType && parts.contains(f->id()) == false))
                    addEffect(f, kColorMovement);

        // Then the chasers, each one with a different color
        for (Function *f : functionsIn(tr("Color Chasers")))
        {
            if (f->type() != Function::SequenceType && f->type() != Function::ChaserType)
                continue;
            QColor color(0xE0, 0xE0, 0xE0);
            for (int i = 0; i < ColorChaseBuilder::PatternCount; i++)
                if (shortName(f) == colorChaserName(i))
                    color = QColor::fromHsv(360 * i / ColorChaseBuilder::PatternCount, 255, 230);
            addEffect(f, color);
        }

        // And everything else
        for (const QString &folder : { tr("Colors"), tr("Color Wheel"), tr("Gobos"), tr("Effects") })
        {
            for (Function *f : functionsIn(folder))
            {
                if (f->type() == Function::RGBMatrixType)
                    addEffect(f, kColorMatrix);
                else if (f->type() == Function::ChaserType || f->type() == Function::SequenceType)
                    addEffect(f, kColorChase);
                else if (f->type() == Function::SceneType && folder == tr("Effects") &&
                         parts.contains(f->id()) == false)
                    addEffect(f, kColorShutter);
            }
        }

        // As many buttons per line as the row above allows, with a minimum of 4
        const int effRight = qMin(usableRight, qMax(contentRight, effStartX + 4 * (btnW + pad) - pad));
        int effX = effStartX, effY = row2Top;
        for (const QPair<Function *, QColor> &effect : effects)
        {
            if (effX > effStartX && effX + btnW > effRight)
            {
                effX = effStartX;
                effY += btnH + pad;
            }
            // below the XY pad there's room for more buttons
            if (effStartX > pad && effX == effStartX && effY >= contentBottom)
                effStartX = effX = pad;

            VCButton *btn = addButton(frame, QRect(effX, effY, btnW, btnH), shortName(effect.first),
                                      effect.first->id(), effect.second);
            if (btn)
                ctrlSection.effects.append(btn);
            effX += btnW + pad;
            contentRight = qMax(contentRight, effX - pad);
            contentBottom = qMax(contentBottom, effY + btnH);
        }

        placeFrame(frame, qMax(contentRight + pad, pad + 2 * (btnW + pad)), contentBottom + pad);
        ctrlSections.append(ctrlSection);
    }

    // Everything is on a single page, so this is as high as needed
    const int pageHeight = frameY + lineH + pad;
    if (pageHeight > page->geometry().height())
        page->setGeometry(QRectF(0, 0, page->geometry().width(), pageHeight));

    // ── External controller mapping (step 5) ────────────────────────────────
    if (m_ctrlMap && m_ctrlUniverse >= 0)
    {
        CtrlSurface surface;
        buildControllerSurface(surface);
        ensureFeedbackPatch();
        m_virtualConsole->setPadColorsEnabled(m_ctrlColors);

        const QList<QPair<VCWidget *, quint32>> pads = assignButtons(surface, cueButtons, ctrlSections);
        for (const QPair<VCWidget *, quint32> &pad : pads)
            mapWidgetControl(pad.first, kBtnPressureID, pad.second);

        // The intensity of all the groups comes before the XY pads
        auto mapFader = [&](VCWidget *widget, quint8 controlID)
        {
            quint32 channel = 0;
            if (nextFaderChannel(surface, channel))
                mapWidgetControl(widget, controlID, channel);
        };
        for (VCWidget *fader : intensityFaders)
            mapFader(fader, kSliderLevelID);
        for (VCWidget *xy : xyPads)
        {
            mapFader(xy, kXYPadPanID);
            mapFader(xy, kXYPadTiltID);
        }
    }

    // Look up the input sources of the new widgets, otherwise
    // they start working only after a project reload
    page->mapChildrenInputSources();

    // Push the initial state out to the controller, so its LEDs show the VC
    // state right away instead of staying dark until the first press.
    if (m_ctrlMap && m_ctrlUniverse >= 0 && m_ctrlFeedback)
    {
        for (VCWidget *w : page->children(true))
            if (w)
                w->updateFeedback();
    }
}

QColor StageWizard::sceneColor(quint32 sceneID) const
{
    Scene *s = qobject_cast<Scene *>(m_doc->function(sceneID));
    if (!s) return QColor();

    int r = 0, g = 0, b = 0;
    bool any = false;

    // A palette scene stores no direct channel values; resolve via its palette.
    for (quint32 pid : s->palettes())
    {
        QLCPalette *p = m_doc->palette(pid);
        if (p && p->type() == QLCPalette::Color)
        {
            QColor c = p->rgbValue();
            if (c.isValid())
                return c;
        }
    }

    // Colour-wheel scenes set a value on a Colour-group channel: resolve the
    // capability the value falls in and use its ColorMacro resource colour.
    for (const SceneValue &sv : s->values())
    {
        Fixture *fx = m_doc->fixture(sv.fxi);
        if (!fx) continue;
        const QLCChannel *c = fx->channel(sv.channel);
        if (!c || c->group() != QLCChannel::Colour) continue;

        const QLCCapability *cap = c->searchCapability(sv.value);
        if (cap && cap->preset() == QLCCapability::ColorMacro)
        {
            QColor wc = cap->resource(0).value<QColor>();
            if (wc.isValid())
                return wc;
        }
    }

    // Fallback: derive from raw RGB/CMY channel values set by the scene.
    for (const SceneValue &sv : s->values())
    {
        Fixture *fx = m_doc->fixture(sv.fxi);
        if (!fx) continue;
        const QLCChannel *c = fx->channel(sv.channel);
        if (!c || c->group() != QLCChannel::Intensity) continue;
        switch (c->colour())
        {
            case QLCChannel::Red:     r = qMax(r, int(sv.value)); any = true; break;
            case QLCChannel::Green:   g = qMax(g, int(sv.value)); any = true; break;
            case QLCChannel::Blue:    b = qMax(b, int(sv.value)); any = true; break;
            case QLCChannel::Cyan:    r = qMax(r, 255 - int(sv.value)); any = true; break;
            case QLCChannel::Magenta: g = qMax(g, 255 - int(sv.value)); any = true; break;
            case QLCChannel::Yellow:  b = qMax(b, 255 - int(sv.value)); any = true; break;
            case QLCChannel::White:
                r = qMax(r, int(sv.value)); g = qMax(g, int(sv.value));
                b = qMax(b, int(sv.value)); any = true; break;
            default: break;
        }
    }

    return any ? QColor(r, g, b) : QColor();
}

QString StageWizard::goboPicture(quint32 sceneID) const
{
    Scene *s = qobject_cast<Scene *>(m_doc->function(sceneID));
    if (!s) return QString();

    // A gobo scene sets one value on a Gobo-group channel; resolve the
    // capability that value falls in and take its picture. The resource is
    // already an absolute path — QLCCapability::loadXML() expands the relative
    // form against the system gobo directory when the definition is read.
    for (const SceneValue &sv : s->values())
    {
        Fixture *fx = m_doc->fixture(sv.fxi);
        if (!fx) continue;
        const QLCChannel *c = fx->channel(sv.channel);
        if (!c || c->group() != QLCChannel::Gobo) continue;

        const QLCCapability *cap = c->searchCapability(sv.value);
        if (cap && cap->preset() == QLCCapability::GoboMacro)
        {
            QString path = cap->resource(0).toString();
            if (!path.isEmpty())
                return path;
        }
    }

    return QString();
}

QColor StageWizard::contrastingTextColor(const QColor &background)
{
    if (!background.isValid())
        return Qt::white;

    // Relative luminance (WCAG): linearise each sRGB component, then weight.
    auto linear = [](int c)
    {
        qreal v = c / 255.0;
        return v <= 0.03928 ? v / 12.92 : qPow((v + 0.055) / 1.055, 2.4);
    };

    qreal lum = 0.2126 * linear(background.red()) +
                0.7152 * linear(background.green()) +
                0.0722 * linear(background.blue());

    // Contrast ratio against white is (1.05 / (lum + 0.05)), against black
    // ((lum + 0.05) / 0.05). They cross at lum = sqrt(1.05 * 0.05) - 0.05.
    return lum > 0.1791 ? QColor(Qt::black) : QColor(Qt::white);
}
