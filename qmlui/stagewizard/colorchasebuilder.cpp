/*
  Q Light Controller Plus
  colorchasebuilder.cpp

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

#include <QMapIterator>
#include <QtMath>
#include <QMap>
#include <QSet>

#include <functional>

#include "colorchasebuilder.h"
#include "qlcfixturemode.h"
#include "qlcfixturehead.h"
#include "qlccapability.h"
#include "fixturegroup.h"
#include "chaserstep.h"
#include "qlcchannel.h"
#include "sequence.h"
#include "fixture.h"
#include "chaser.h"
#include "scene.h"
#include "doc.h"

/** Above this number, adjacent columns move together. This keeps the length
 *  of the patterns, which depends on the columns, within a few bars */
#define MAX_COLUMNS 16

namespace
{
    QColor scaled(const QColor &color, qreal level)
    {
        level = qBound(qreal(0), level, qreal(1));
        return QColor(qRound(color.red() * level), qRound(color.green() * level),
                      qRound(color.blue() * level));
    }

    QColor mixed(const QColor &a, const QColor &b, qreal amount)
    {
        return QColor(qRound(a.red() + (b.red() - a.red()) * amount),
                      qRound(a.green() + (b.green() - a.green()) * amount),
                      qRound(a.blue() + (b.blue() - a.blue()) * amount));
    }

    /** The middle DMX value of the range that opens a shutter, or -1 */
    int shutterOpenValue(const QLCChannel *channel)
    {
        for (const QLCCapability *cap : channel->capabilities())
            if (cap->preset() == QLCCapability::ShutterOpen)
                return (cap->min() + cap->max()) / 2;

        for (const QLCCapability *cap : channel->capabilities())
            if (cap->name().contains(QLatin1String("open"), Qt::CaseInsensitive))
                return (cap->min() + cap->max()) / 2;

        return -1;
    }
}

/*********************************************************************
 * Fixtures
 *********************************************************************/

ColorChaseBuilder::ColorChaseBuilder(Doc *doc, quint32 groupID, const QList<quint32> &fixtureIDs)
    : m_doc(doc)
    , m_theme(Rainbow)
    , m_speed(Normal)
    , m_beatSync(false)
    , m_hasMixers(false)
    , m_columns(1)
    , m_rows(1)
{
    // Heads by position. The coordinates of the grid are compacted, since it can
    // have empty columns, which would make the patterns stop for a while
    QList<QPair<QLCPoint, GroupHead>> heads;
    FixtureGroup *group = m_doc->fixtureGroup(groupID);
    if (group != nullptr)
    {
        QMapIterator<QLCPoint, GroupHead> it(group->headsMap());
        while (it.hasNext())
        {
            it.next();
            if (it.value().isValid() && fixtureIDs.contains(it.value().fxi))
                heads.append(qMakePair(it.key(), it.value()));
        }
    }

    if (heads.isEmpty())
    {
        // no grid: a single row in the order of the fixtures
        int x = 0;
        for (quint32 id : fixtureIDs)
        {
            Fixture *fixture = m_doc->fixture(id);
            for (int h = 0; fixture != nullptr && h < fixture->heads(); h++)
                heads.append(qMakePair(QLCPoint(x++, 0), GroupHead(id, h)));
        }
    }

    if (heads.isEmpty())
        return;

    QMap<int, int> columns, rows;
    for (const QPair<QLCPoint, GroupHead> &head : heads)
    {
        columns[head.first.x()] = 0;
        rows[head.first.y()] = 0;
    }

    int index = 0;
    m_columns = qMin(int(columns.count()), MAX_COLUMNS);
    for (auto it = columns.begin(); it != columns.end(); ++it)
        it.value() = (index++ * m_columns) / columns.count();
    index = 0;
    m_rows = rows.count();
    for (auto it = rows.begin(); it != rows.end(); ++it)
        it.value() = index++;

    for (const QPair<QLCPoint, GroupHead> &head : heads)
        addCell(head.second.fxi, head.second.head, columns.value(head.first.x()), rows.value(head.first.y()));

    // channels shared by the whole fixture
    QSet<quint32> mixers, dimmable;
    for (const Cell &cell : m_cells)
    {
        if (cell.level.isEmpty())
            mixers.insert(cell.fixtureID);
        dimmable.insert(cell.fixtureID);
    }

    QSet<quint32> done;
    for (const Cell &cell : m_cells)
    {
        Fixture *fixture = m_doc->fixture(cell.fixtureID);
        if (done.contains(cell.fixtureID))
            continue;
        done.insert(cell.fixtureID);

        for (quint32 ch = 0; ch < fixture->channels(); ch++)
        {
            const QLCChannel *channel = fixture->channel(ch);
            if (channel == nullptr)
                continue;

            // Colours are nothing without light: the chaser must
            // work also when nothing else is raising the dimmers
            if (channel->group() == QLCChannel::Intensity &&
                channel->colour() == QLCChannel::NoColour && mixers.contains(cell.fixtureID))
            {
                m_fixedValues.append(SceneValue(cell.fixtureID, ch, 255));
            }
            else if (channel->group() == QLCChannel::Shutter)
            {
                int value = shutterOpenValue(channel);
                if (value >= 0)
                    m_fixedValues.append(SceneValue(cell.fixtureID, ch, uchar(value)));
            }
        }
    }
}

void ColorChaseBuilder::addCell(quint32 fixtureID, int head, int column, int row)
{
    Fixture *fixture = m_doc->fixture(fixtureID);
    if (fixture == nullptr)
        return;

    QLCFixtureHead fxHead = fixture->head(head);
    Cell cell;
    cell.fixtureID = fixtureID;
    cell.column = column;
    cell.row = row;
    cell.rgb = fxHead.rgbChannels();
    cell.cmy = fxHead.cmyChannels();
    if (cell.rgb.count() != 3)
        cell.rgb.clear();
    if (cell.cmy.count() != 3)
        cell.cmy.clear();

    // Channels of a head might be not listed when a
    // fixture has a single head, so look at all of them
    QList<quint32> channels;
    if (fixture->heads() > 1)
        channels = fxHead.channels();
    else
        for (quint32 ch = 0; ch < fixture->channels(); ch++)
            channels.append(ch);

    const bool mixes = cell.rgb.isEmpty() == false || cell.cmy.isEmpty() == false;

    for (quint32 ch : channels)
    {
        const QLCChannel *channel = fixture->channel(ch);
        if (channel == nullptr || channel->group() != QLCChannel::Intensity ||
            channel->controlByte() != QLCChannel::MSB)
            continue;

        if (channel->colour() == QLCChannel::NoColour)
        {
            if (mixes == false)
                cell.level.append(ch);
        }
        else if (mixes && cell.rgb.contains(ch) == false && cell.cmy.contains(ch) == false)
        {
            if (channel->colour() == QLCChannel::White)
                cell.white.append(ch);
            else
                cell.unused.append(ch);
        }
    }

    if (mixes)
        m_hasMixers = true;
    else if (cell.level.isEmpty())
        return;

    m_cells.append(cell);
}

/*********************************************************************
 * Patterns
 *********************************************************************/

QColor ColorChaseBuilder::themeColor(Theme theme, qreal position)
{
    position -= qFloor(position);

    if (theme == Rainbow)
        return QColor::fromHsvF(position, 1.0, 1.0).toRgb();

    QList<QColor> colors;
    switch (theme)
    {
        case Fire:
            colors << QColor(255, 0, 0) << QColor(255, 70, 0) << QColor(255, 170, 0) << QColor(255, 30, 0);
        break;
        case Ocean:
            colors << QColor(0, 0, 255) << QColor(0, 140, 255) << QColor(0, 255, 200) << QColor(60, 0, 255);
        break;
        case Neon:
            colors << QColor(255, 0, 160) << QColor(0, 255, 255) << QColor(130, 255, 0) << QColor(150, 0, 255);
        break;
        case Sunset:
        default:
            colors << QColor(255, 90, 0) << QColor(255, 0, 80) << QColor(150, 0, 255) << QColor(255, 160, 30);
        break;
    }

    qreal scaledPos = position * colors.count();
    int first = int(scaledPos) % colors.count();
    return mixed(colors.at(first), colors.at((first + 1) % colors.count()), scaledPos - int(scaledPos));
}

QList<ColorChaseBuilder::Frame> ColorChaseBuilder::frames(Pattern pattern, int columns, int rows, Theme theme)
{
    QList<Frame> list;
    const int cols = qMax(1, columns);
    rows = qMax(1, rows);
    const QColor white(255, 255, 255);

    // Add a step, with a color for each cell provided by a function
    auto addFrame = [&](int duration, int fade, const std::function<QColor(int, int)> &colorAt)
    {
        Frame frame;
        frame.duration = duration;
        frame.fade = fade;
        for (int row = 0; row < rows; row++)
            for (int col = 0; col < cols; col++)
                frame.cells.append(colorAt(col, row));
        list.append(frame);
    };

    switch (pattern)
    {
        case Wave:
        {
            const int steps = 16;
            for (int s = 0; s < steps; s++)
            {
                const qreal time = qreal(s) / steps;
                addFrame(500, 500, [&](int col, int row)
                {
                    const qreal pos = qreal(col) / cols;
                    const qreal crest = 0.5 + 0.5 * qCos(2 * M_PI * (pos - 2 * time + row * 0.25));
                    return scaled(themeColor(theme, pos * 0.75 + time + row * 0.15), 0.25 + 0.75 * crest);
                });
            }
        }
        break;

        case Comet:
        {
            // back and forth, without repeating the ends
            const int steps = cols > 2 ? cols * 2 - 2 : 4;
            const int tail = qMax(2, cols / 2);
            const int duration = cols > 5 ? 250 : 500;
            for (int s = 0; s < steps; s++)
            {
                const qreal time = qreal(s) / steps;
                addFrame(duration, duration / 2, [&](int col, int row)
                {
                    // odd rows go the opposite way
                    const int target = row % 2 ? cols - 1 - col : col;
                    qreal level = 0;
                    for (int t = 0; t <= tail; t++)
                    {
                        const int at = ((s - t) % steps + steps) % steps;
                        const int head = at < cols ? at : steps - at;
                        if (head == target)
                        {
                            level = qPow(0.55, t);
                            break;
                        }
                    }
                    const QColor background = scaled(themeColor(theme, time + 0.5), 0.12);
                    const QColor color = level == 1.0 ? mixed(themeColor(theme, time), white, 0.35)
                                                      : themeColor(theme, time);
                    return mixed(background, color, level);
                });
            }
        }
        break;

        case CenterBurst:
        {
            const int rings = (cols + 1) / 2;
            const int colors = 4;
            for (int c = 0; c < colors; c++)
            {
                const QColor current = themeColor(theme, qreal(c) / colors);
                const QColor previous = themeColor(theme, qreal(c + colors - 1) / colors);
                for (int r = 0; r < rings; r++)
                {
                    const bool last = r == rings - 1;
                    addFrame(last ? 1000 : 250, last ? 250 : 125, [&](int col, int)
                    {
                        int ring = int(qAbs(col - (cols - 1) / 2.0));
                        // even colours open from the centre, odd ones close from the sides
                        if (c % 2)
                            ring = rings - 1 - ring;
                        if (ring > r)
                            return scaled(previous, 0.3);
                        return ring == r && last == false ? mixed(current, white, 0.6) : current;
                    });
                }
            }
        }
        break;

        case Weave:
        {
            const int steps = 16;
            for (int s = 0; s < steps; s++)
            {
                const qreal time = qreal(s) / steps;
                addFrame(500, 250, [&](int col, int row)
                {
                    const qreal pos = qreal(col) / cols;
                    const bool even = (col + row) % 2 == 0;
                    // on every other step one of the two threads goes behind
                    const bool behind = s % 4 == (even ? 1 : 3);
                    return scaled(themeColor(theme, even ? pos + time : 0.5 + pos - time), behind ? 0.1 : 1.0);
                });
            }
        }
        break;

        case Build:
        {
            const int colors = 4;
            QVector<QColor> cells(cols, QColor(0, 0, 0));
            for (int c = 0; c < colors; c++)
            {
                const QColor color = themeColor(theme, qreal(c) / colors);
                for (int i = 0; i < cols; i++)
                {
                    int at = i;                                             // left to right
                    if (c == 1)
                        at = cols - 1 - i;                                  // right to left
                    else if (c == 2)
                        at = i % 2 ? cols - 1 - i / 2 : i / 2;              // from the sides
                    else if (c == 3)
                        at = i % 2 ? (cols - 1) / 2 + (i + 1) / 2 : (cols - 1) / 2 - i / 2; // from the centre
                    cells[qBound(0, at, cols - 1)] = color;

                    addFrame(i == cols - 1 ? 1000 : 250, 0, [&](int col, int row)
                    { return cells.at(row % 2 ? cols - 1 - col : col); });
                }
            }
            // a final hit, before starting over from the dark
            addFrame(500, 0, [&](int, int) { return white; });
            addFrame(500, 500, [&](int, int) { return QColor(0, 0, 0); });
        }
        break;

        case Storm:
        default:
        {
            // a syncopated bar of 4 beats, repeated with different colours
            const int rhythm[] = { 500, 500, 250, 250, 500, 1000, 500, 500 };
            const int tones = 8;
            // a fixed seed, to always get the same result
            quint32 seed = 20261226;
            auto random = [&seed](int max)
            {
                seed ^= seed << 13;
                seed ^= seed >> 17;
                seed ^= seed << 5;
                return int(seed % quint32(max));
            };

            QVector<int> previous(cols * rows, -1);
            for (int s = 0; s < 32; s++)
            {
                QVector<int> current(cols * rows, -1);
                const int duration = rhythm[s % 8];
                addFrame(duration, duration == 1000 ? 500 : 0, [&](int col, int row)
                {
                    const int index = row * cols + col;
                    const int chance = random(100);
                    if (chance < 20 && cols > 1)
                        return QColor(0, 0, 0);
                    if (chance < 28)
                        return white;

                    // never the same colour as before, nor as the one beside
                    int tone = random(tones);
                    while (tone == previous.at(index) || (col > 0 && tone == current.at(index - 1)))
                        tone = (tone + 1) % tones;
                    current[index] = tone;
                    return themeColor(theme, qreal(tone) / tones);
                });
                previous = current;
            }
        }
        break;
    }

    // Always last a whole number of beats, to not drift away from the music
    int total = 0;
    for (const Frame &frame : list)
        total += frame.duration;
    if (total % 1000)
        list.last().duration += 1000 - total % 1000;

    return list;
}

/*********************************************************************
 * Functions
 *********************************************************************/

uint ColorChaseBuilder::chaserTime(int time) const
{
    if (m_speed == Slow)
        time *= 2;
    else if (m_speed == Fast)
        time /= 2;

    // a beat at 120 BPM lasts 500ms
    return uint(m_beatSync ? time : time / 2);
}

Sequence *ColorChaseBuilder::build(Pattern pattern, const QString &name, const QString &path,
                                   quint32 *sceneID) const
{
    if (isValid() == false)
        return nullptr;

    QList<QList<SceneValue>> steps;
    const QList<Frame> frameList = frames(pattern, m_columns, m_rows, m_theme);

    for (const Frame &frame : frameList)
    {
        // a map keeps the values sorted and without duplicates
        QMap<SceneValue, uchar> values;
        for (const SceneValue &value : m_fixedValues)
            values[value] = value.value;

        for (const Cell &cell : m_cells)
        {
            const QColor color = frame.cells.at(cell.row * m_columns + cell.column);
            const int rgb[3] = { color.red(), color.green(), color.blue() };

            for (int i = 0; i < 3; i++)
            {
                if (cell.rgb.isEmpty() == false)
                    values[SceneValue(cell.fixtureID, cell.rgb.at(i))] = uchar(rgb[i]);
                if (cell.cmy.isEmpty() == false)
                    values[SceneValue(cell.fixtureID, cell.cmy.at(i))] = uchar(255 - rgb[i]);
            }
            // white helps only the part of the colour which is not saturated
            for (quint32 ch : cell.white)
                values[SceneValue(cell.fixtureID, ch)] = uchar(qMin(rgb[0], qMin(rgb[1], rgb[2])));
            for (quint32 ch : cell.unused)
                values[SceneValue(cell.fixtureID, ch)] = 0;
            for (quint32 ch : cell.level)
                values[SceneValue(cell.fixtureID, ch)] = uchar(qMax(rgb[0], qMax(rgb[1], rgb[2])));
        }

        QList<SceneValue> list;
        for (auto it = values.constBegin(); it != values.constEnd(); ++it)
            list.append(SceneValue(it.key().fxi, it.key().channel, it.value()));
        steps.append(list);
    }

    // The Scene bound to a Sequence only tells which channels are used
    Scene *scene = new Scene(m_doc);
    scene->setName(name);
    scene->setPath(path);
    scene->setVisible(false);
    for (const SceneValue &value : steps.first())
        scene->setValue(SceneValue(value.fxi, value.channel, 0));

    if (m_doc->addFunction(scene) == false)
    {
        delete scene;
        return nullptr;
    }

    Sequence *sequence = new Sequence(m_doc);
    sequence->setName(name);
    sequence->setPath(path);
    sequence->setBoundSceneID(scene->id());
    if (m_beatSync)
        sequence->setTempoType(Function::Beats);
    sequence->setRunOrder(Function::Loop);
    sequence->setFadeInMode(Chaser::PerStep);
    sequence->setFadeOutMode(Chaser::PerStep);
    sequence->setDurationMode(Chaser::PerStep);

    for (int i = 0; i < steps.count(); i++)
    {
        const uint duration = chaserTime(frameList.at(i).duration);
        const uint fade = chaserTime(frameList.at(i).fade);
        ChaserStep step(scene->id(), fade, duration - fade, 0);
        step.values = steps.at(i);
        sequence->addStep(step);
    }

    if (m_doc->addFunction(sequence) == false)
    {
        delete sequence;
        m_doc->deleteFunction(scene->id());
        return nullptr;
    }

    if (sceneID != nullptr)
        *sceneID = scene->id();

    return sequence;
}

Chaser *ColorChaseBuilder::buildMedley(const QList<quint32> &functionIDs, const QString &name,
                                       const QString &path) const
{
    if (functionIDs.isEmpty())
        return nullptr;

    Chaser *chaser = new Chaser(m_doc);
    chaser->setName(name);
    chaser->setPath(path);
    if (m_beatSync)
        chaser->setTempoType(Function::Beats);
    chaser->setRunOrder(Function::Loop);
    // Default means that the functions being played keep their own fades
    chaser->setFadeInMode(Chaser::Default);
    chaser->setFadeOutMode(Chaser::Default);
    chaser->setDurationMode(Chaser::Common);
    // two bars each, regardless of the speed
    chaser->setDuration(m_beatSync ? 8000 : 4000);

    for (quint32 id : functionIDs)
        chaser->addStep(ChaserStep(id));

    if (m_doc->addFunction(chaser) == false)
    {
        delete chaser;
        return nullptr;
    }

    return chaser;
}
