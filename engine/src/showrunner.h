/*
  Q Light Controller
  showrunner.h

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

#ifndef SHOWRUNNER_H
#define SHOWRUNNER_H

#include <QObject>
#include <QMutex>
#include <QMap>

#include <function.h>

class ShowFunction;
class Function;
class Track;
class Show;
class Doc;

/** @addtogroup engine_functions Functions
 * @{
 */

class ShowRunner final : public QObject
{
    Q_OBJECT

public:
    ShowRunner(const Doc *doc, quint32 showID, quint32 startTime = 0);
    ~ShowRunner();

    /** Start the runner */
    void start();

    /** If running, pauses the runner and all the current running functions. */
    void setPause(bool enable);

    /** Stop the runner */
    void stop();

    void write(MasterTimer *timer);

    /** Set the BPM number the Show runs at. 0 to follow the global one */
    void setOwnBPM(int bpm);

    /** Forget about the given item, which is about to be deleted,
     *  and stop its Function if it is running */
    void releaseShowFunction(const ShowFunction *sf);

    /** Forget about the Function with the given $id, which is about to be deleted */
    void releaseFunction(quint32 id);

private:
    const Doc *m_doc;

    /** The reference of the show to play */
    Show* m_show;

    /** The list of time-based Functions the Show needs to play */
    QList <ShowFunction *> m_timeFunctions;

    /** Index of the item in m_timeFunctions to be considered for playback */
    int m_currentTimeFunctionIndex;

    /** Elapsed time since runner start. Used also to move the cursor in the track view */
    quint32 m_elapsedTime;

    /** The list of beat-based Functions the Show needs to play */
    QList <ShowFunction *> m_beatFunctions;

    /** Index of the item in m_beatFunctions to be considered for playback */
    int m_currentBeatFunctionIndex;

    /** Elapsed beats since runner start */
    quint32 m_elapsedBeats;

    /** Flag used to sinchronize playback to beats */
    bool beatSynced;

    /** m_elapsedTime at the moment beatSynced became true, and the ms
     *  equivalent of m_elapsedBeats at that same moment (i.e. the resumed
     *  beat position, if any). Used to derive a smoothly advancing, but
     *  beat-zeroed, cursor position for a BPM based Show (see write()) */
    quint32 m_syncElapsedTime;
    quint32 m_syncBeatsTime;

    /** Total time (in ms) the runner has to run, computed from m_timeFunctions */
    quint32 m_totalRunTime;

    /** Total time (in beats, expressed as ms, i.e. 1000 per beat) the
     *  runner has to run, computed from m_beatFunctions */
    quint32 m_totalRunBeats;

    /** An item being played. All the times are in the Function
     *  unit: milliseconds or beats, with 1000 units per beat */
    struct RunningItem
    {
        ShowFunction *m_item;
        Function *m_function;
        const Track *m_track;
        quint32 m_startTime;
        quint32 m_endTime;
        /** When to stop the Function. This comes before m_endTime if the
         *  Function has to fade out by itself, to be done on m_endTime */
        quint32 m_stopTime;
        /** Fade times set on the item, or Function::defaultSpeed() */
        uint m_fadeIn;
        uint m_fadeOut;
        /** If true, the fades are performed here through the intensity */
        bool m_envelope;
        /** Attribute override ID used to control the intensity */
        int m_overrideId;
        /** The last intensity set, to avoid setting it at every tick */
        qreal m_intensity;
    };

    /** List of the items currently running */
    QList<RunningItem> m_runningQueue;

    /** The BPM number of the Show or 0 if it follows the global one */
    int m_ownBPM;

    /** Request to align the MasterTimer beats to the Show timeline */
    bool m_beatSyncNeeded;

    /** Time when the last beat occurred. Used only without a BPM number */
    quint32 m_lastBeatTime;

private:
    /** Return true if the beat-based timeline is advancing */
    bool beatsRunning() const;

    /** The current position with a resolution finer than a single beat,
     *  in the time unit of the given Function */
    quint32 currentPosition(const Function *function) const;

    /** Return the intensity of an item at the given position. This
     *  is the one of the track, scaled by the item's fades, if any */
    qreal itemIntensity(const RunningItem &item, quint32 position) const;

    /** Update the intensity of the items having fades */
    void updateFades();

    /** Stop the Function of the item at $index and remove it from the queue */
    void stopItem(int index);

    /** Convert a fade time of an item to the unit expected by its Function */
    uint nativeFade(const Function *function, uint fade) const;

    FunctionParent functionParent() const;

    /** Return true if $function is in the running queue for any item */
    bool isQueued(Function *function) const;

    /** Start the Function of $sf with the given $startTime offset and add it
     *  to the running queue. Does not restart an already running Function */
    void startShowFunction(ShowFunction *sf, Function *f, quint32 startTime);

signals:
    void timeChanged(quint32 time);
    void showFinished();

    /************************************************************************
     * Intensity
     ************************************************************************/
public:
    /**
     * Adjust the intensity of show track
     */
    void adjustIntensity(qreal fraction, const Track *track);

private:
    QMap<quint32, qreal> m_intensityMap;

};

/** @} */

#endif
