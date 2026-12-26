/*
  Q Light Controller Plus
  colorchasebuilder.h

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

#ifndef COLORCHASEBUILDER_H
#define COLORCHASEBUILDER_H

#include <QColor>
#include <QList>
#include <QVector>

#include "scenevalue.h"

class Doc;
class Chaser;
class Sequence;

/** Builds multi-step colour chasers travelling across the fixtures of a group.
 *
 *  Each chaser is a Sequence, so it takes a single entry in the functions
 *  list no matter how many steps it has, and each step can be edited.
 *  The fixtures are ordered by their position on the FixtureGroup grid and
 *  every head is a pixel, so LED bars are animated along their length. */
class ColorChaseBuilder final
{
public:
    enum Pattern
    {
        Wave = 0,       ///< A gradient travelling across the rig, with a brightness crest
        Comet,          ///< A bright head with a fading tail, bouncing over a dim background
        CenterBurst,    ///< Colours opening from the centre and closing from the sides
        Weave,          ///< Even and odd fixtures moving in opposite directions
        Build,          ///< Colours stacking up one fixture at a time
        Storm,          ///< Pseudo-random colours with a syncopated rhythm
        PatternCount
    };

    enum Theme { Rainbow = 0, Fire, Ocean, Neon, Sunset, ThemeCount };
    enum Speed { Slow = 0, Normal, Fast };

    /** One step of a pattern. Times are in thousandths of a beat */
    struct Frame
    {
        QVector<QColor> cells;  ///< rows * columns, row-major
        int duration = 1000;
        int fade = 0;
    };

    ColorChaseBuilder(Doc *doc, quint32 groupID, const QList<quint32> &fixtureIDs);

    void setTheme(Theme theme) { m_theme = theme; }
    void setSpeed(Speed speed) { m_speed = speed; }

    /** If true, the chasers follow the BPM number. Otherwise
     *  they have the equivalent times at 120 BPM */
    void setBeatSync(bool enable) { m_beatSync = enable; }

    /** Return true if there is at least a head able to mix colours */
    bool isValid() const { return m_hasMixers; }

    int columns() const { return m_columns; }
    int rows() const { return m_rows; }

    /** Create a chaser and add it to the Doc, along with the hidden Scene it
     *  is bound to, whose ID is written in $sceneID. nullptr on failure */
    Sequence *build(Pattern pattern, const QString &name, const QString &path,
                    quint32 *sceneID = nullptr) const;

    /** Create a Chaser playing the given functions one after the other */
    Chaser *buildMedley(const QList<quint32> &functionIDs, const QString &name,
                        const QString &path) const;

    /** The steps of a pattern over a grid of the given size */
    static QList<Frame> frames(Pattern pattern, int columns, int rows, Theme theme);

    /** The color of a theme at $position, which wraps around every 1.0 */
    static QColor themeColor(Theme theme, qreal position);

private:
    /** Convert a time of a Frame to the unit used by the chasers */
    uint chaserTime(int time) const;

    /** A single pixel: the channels of a head, with its position */
    struct Cell
    {
        int column = 0;
        int row = 0;
        quint32 fixtureID = 0;
        QVector<quint32> rgb;       ///< red, green, blue channels, or empty
        QVector<quint32> cmy;       ///< cyan, magenta, yellow channels, or empty
        QList<quint32> white;       ///< white channels, following the RGB ones
        QList<quint32> unused;      ///< amber, UV and such: kept off
        QList<quint32> level;       ///< dimmers of a head that can't mix colours
    };

    void addCell(quint32 fixtureID, int head, int column, int row);

private:
    Doc *m_doc;
    Theme m_theme;
    Speed m_speed;
    bool m_beatSync;
    bool m_hasMixers;
    int m_columns;
    int m_rows;
    QList<Cell> m_cells;

    /** Values common to every step: dimmers full, shutters open */
    QList<SceneValue> m_fixedValues;
};

#endif
