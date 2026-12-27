/*
  Q Light Controller Plus
  padcolors.cpp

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

#include <QStringList>
#include <QMap>

#include <climits>

#include "padcolors.h"
#include "qlcinputprofile.h"
#include "qlcinputchannel.h"

/** A color whose brightest component is below this value is considered black */
#define BLACK_THRESHOLD     16

/** Same as above, but for the requested color. Darker buttons can stay off */
#define DARK_THRESHOLD      48

/** How much the inactive pads are darkened by the Steady effect, in percentage */
#define STEADY_DARKER       300

namespace
{

typedef QMap<uchar, QPair<QString, QColor>> ColorTable;

bool containsAny(const QString &label, const QStringList &words)
{
    for (const QString &word : words)
    {
        if (label.contains(word, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

const QStringList &blinkWords()
{
    static const QStringList words({ "blink", "flash" });
    return words;
}

const QStringList &pulseWords()
{
    static const QStringList words({ "puls" });
    return words;
}

/** Return the first MIDI channel whose label contains one of $words, or -1 */
int animationChannel(const QLCInputProfile *profile, const QStringList &words)
{
    QMapIterator<uchar, QString> it(profile->midiChannelTable());
    while (it.hasNext())
    {
        it.next();
        if (containsAny(it.value(), words))
            return it.key();
    }
    return -1;
}

int brightness(const QColor &color)
{
    return qMax(color.red(), qMax(color.green(), color.blue()));
}

/** Return the value of the entry of $table closest to $color, or -1. Some controllers
 *  have entries that blink by themselves: $blinking tells which kind to look for.
 *  A color which is not dark is never matched to black, even if this is the closest
 *  one (e.g. blue on a controller with just red and green LEDs) */
int closestColor(const ColorTable &table, const QColor &color, bool blinking, bool allowBlack)
{
    int bestValue = -1;
    int bestDistance = INT_MAX;

    QMapIterator<uchar, QPair<QString, QColor>> it(table);
    while (it.hasNext())
    {
        it.next();
        const QColor &entry = it.value().second;

        if (entry.isValid() == false ||
            containsAny(it.value().first, blinkWords()) != blinking ||
            (allowBlack == false && brightness(entry) < BLACK_THRESHOLD))
                continue;

        const int dr = entry.red() - color.red();
        const int dg = entry.green() - color.green();
        const int db = entry.blue() - color.blue();
        const int distance = dr * dr + dg * dg + db * db;

        if (distance < bestDistance)
        {
            bestDistance = distance;
            bestValue = it.key();
        }
    }

    return bestValue;
}

} // namespace

bool PadColors::isSupported(const QLCInputProfile *profile, const QLCInputChannel *channel)
{
    if (profile == nullptr || channel == nullptr ||
        channel->type() != QLCInputChannel::Button || profile->hasColorTable() == false)
            return false;

    // On some controllers only the pads have colors, while the other buttons have
    // a single color LED. The profile tells them apart by lighting the pads with
    // an entry of the color table. If no button does, then assume that all of them
    // are the same
    const ColorTable table = profile->colorTable();
    auto isDeclared = [&table](const QLCInputChannel *ch)
    {
        // UCHAR_MAX is the default value
        return ch->upperValue() != UCHAR_MAX && table.contains(ch->upperValue());
    };
    if (isDeclared(channel))
        return true;

    QMapIterator<quint32, QLCInputChannel *> it(profile->channels());
    while (it.hasNext())
    {
        it.next();
        if (it.value()->type() == QLCInputChannel::Button && isDeclared(it.value()))
            return false;
    }

    return true;
}

PadColors::Feedback PadColors::feedback(const QLCInputProfile *profile, const QLCInputChannel *channel,
                                        const QColor &color, PadState state, Effect effect)
{
    Feedback result;
    if (profile == nullptr || channel == nullptr)
        return result;

    const ColorTable table = profile->colorTable();
    result.params = profile->channelExtraParams(channel);

    auto setValue = [&result](int value)
    {
        // The MIDI plugin translates 0 to a Note Off, that is ignored by some
        // controllers. 1 is a Note On with velocity 0, which works everywhere
        result.value = uchar(qBound(1, value, UCHAR_MAX));
    };

    const int offValue = closestColor(table, Qt::black, false, true);
    setValue(offValue);

    if (state == Off || color.isValid() == false)
        return result;

    const bool allowBlack = brightness(color) < DARK_THRESHOLD;
    const int colorValue = closestColor(table, color, false, allowBlack);

    if (effect != Steady)
    {
        const int blink = animationChannel(profile, blinkWords());
        const int pulse = animationChannel(profile, pulseWords());
        int animation = blink;
        if (pulse >= 0 && (blink < 0 || effect == Pulsing || state == Monitoring))
            animation = pulse;
        const int blinkingValue = animation < 0 ? closestColor(table, color, true, allowBlack) : -1;

        // without any animation the active pads can't be told
        // apart, so go on with the Steady effect
        if (animation >= 0 || blinkingValue >= 0)
        {
            setValue(state == Inactive || animation >= 0 ? colorValue : blinkingValue);
            if (state != Inactive && animation >= 0)
                result.params = animation;
            return result;
        }
    }

    if (state == Inactive)
    {
        // a controller with a few colors has no darker version of them
        const int darkValue = closestColor(table, color.darker(STEADY_DARKER), false, allowBlack);
        setValue(darkValue == colorValue ? offValue : darkValue);
    }
    else
    {
        setValue(colorValue);
    }

    return result;
}
