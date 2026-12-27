/*
  Q Light Controller Plus
  padcolors.h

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

#ifndef PADCOLORS_H
#define PADCOLORS_H

#include <QVariant>
#include <QColor>

class QLCInputProfile;
class QLCInputChannel;

/**
 * Translates the color of a Virtual Console button into the feedback which
 * lights the pad of a controller (e.g. Akai APC Mini mk2, Novation Launchpad)
 * with the most similar color.
 *
 * Everything comes from the input profile: the color table lists the colors
 * that a pad can show, while the MIDI channels table (when present) lists
 * the brightness levels and the animations.
 */
class PadColors final
{
public:
    /** How the pad of an active button stands out from the inactive ones */
    enum Effect
    {
        Blinking = 0,
        Pulsing,
        /** Full color when active, darker color when inactive */
        Steady
    };

    enum PadState
    {
        Off = 0,
        Inactive,
        Active,
        /** The Function is running, but it was not started by the button */
        Monitoring
    };

    struct Feedback
    {
        uchar value = 0;
        QVariant params;
    };

    /** Return true if $channel is a button that can be lit with
     *  the colors listed in $profile */
    static bool isSupported(const QLCInputProfile *profile, const QLCInputChannel *channel);

    /** Return the feedback to show $color on the pad bound to $channel */
    static Feedback feedback(const QLCInputProfile *profile, const QLCInputChannel *channel,
                             const QColor &color, PadState state, Effect effect);
};

#endif
