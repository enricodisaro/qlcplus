/*
  Q Light Controller
  showrunner.cpp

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

#include <QMutex>
#include <QDebug>

#include "showrunner.h"
#include "function.h"
#include "track.h"
#include "show.h"
#include "doc.h"
#include "inputoutputmap.h"
#include "mastertimer.h"
#include "showfunction.h"

static bool compareShowFunctions(const ShowFunction *sf1, const ShowFunction *sf2)
{
    if (sf1->startTime() < sf2->startTime())
        return true;
    return false;
}

ShowRunner::ShowRunner(const Doc* doc, quint32 showID, quint32 startTime)
    : QObject(NULL)
    , m_doc(doc)
    , m_currentTimeFunctionIndex(0)
    , m_elapsedTime(startTime)
    , m_currentBeatFunctionIndex(0)
    , m_elapsedBeats(0)
    , beatSynced(false)
    , m_syncElapsedTime(0)
    , m_syncBeatsTime(0)
    , m_totalRunTime(0)
    , m_totalRunBeats(0)
    , m_ownBPM(0)
    , m_beatSyncNeeded(true)
    , m_lastBeatTime(startTime)
{
    Q_ASSERT(m_doc != NULL);
    Q_ASSERT(showID != Show::invalidId());

    m_show = qobject_cast<Show*>(m_doc->function(showID));
    if (m_show == NULL)
        return;

    /* startTime (e.g. coming from the cursor position) is always real
       milliseconds. If playback doesn't start from 0, m_elapsedBeats needs
       the equivalent estimate in "beats as ms" too, otherwise every Play
       would always start counting beats from 0 regardless of where
       playback actually begins - making beat-based Functions that should
       already be running (or long finished) at startTime behave as if
       playback had just begun. This is only a starting estimate: once the
       first real beat lands (see beatSynced in write()), m_elapsedBeats
       keeps advancing in lockstep with the actual beat clock from there */
    m_ownBPM = m_show->ownBPM();
    if (m_ownBPM > 0)
    {
        m_elapsedBeats = quint32((quint64(startTime) * m_ownBPM) / 60);
    }
    else if (startTime > 0)
    {
        int bpm = m_doc->inputOutputMap()->bpmNumber();
        if (bpm > 0)
            m_elapsedBeats = Function::timeToBeats(startTime, 60000 / bpm);
    }

    foreach (Track *track, m_show->tracks())
    {
        // some sanity checks
        if (track == NULL ||
            track->id() == Track::invalidId())
                continue;

        if (track->isMute())
            continue;

        // get all the functions of the track and append them to the runner queue
        foreach (ShowFunction *sfunc, track->showFunctions())
        {
            Function *f = m_doc->function(sfunc->functionID());
            if (f == NULL)
                continue;

            // beat-based items are placed in "beats as ms", so they must be
            // compared with the beat position, not with real milliseconds
            quint32 startPosition = f->tempoType() == Function::Time ? startTime : m_elapsedBeats;
            if (sfunc->startTime() + sfunc->duration(m_doc) <= startPosition)
                continue;

            if (f->tempoType() == Function::Time)
            {
                m_timeFunctions.append(sfunc);
                if (sfunc->startTime() + sfunc->duration(m_doc) > m_totalRunTime)
                    m_totalRunTime = sfunc->startTime() + sfunc->duration(m_doc);
            }
            else
            {
                m_beatFunctions.append(sfunc);
                if (sfunc->startTime() + sfunc->duration(m_doc) > m_totalRunBeats)
                    m_totalRunBeats = sfunc->startTime() + sfunc->duration(m_doc);
            }
        }

        // Initialize the intensity map
        m_intensityMap[track->id()] = 1.0;
    }

    std::sort(m_timeFunctions.begin(), m_timeFunctions.end(), compareShowFunctions);
    std::sort(m_beatFunctions.begin(), m_beatFunctions.end(), compareShowFunctions);

#if 1
    qDebug() << "Ordered list of ShowFunctions (time):";
    foreach (ShowFunction *sfunc, m_timeFunctions)
        qDebug() << "[Show] Function ID:" << sfunc->functionID() << "start time:" << sfunc->startTime() << "duration:" << sfunc->duration(m_doc);

    qDebug() << "Ordered list of ShowFunctions (beats):";
    foreach (ShowFunction *sfunc, m_beatFunctions)
        qDebug() << "[Show] Function ID:" << sfunc->functionID() << "start time:" << sfunc->startTime() << "duration:" << sfunc->duration(m_doc);
#endif
    m_runningQueue.clear();

    qDebug() << "ShowRunner created";
}

ShowRunner::~ShowRunner()
{
    m_doc->masterTimer()->releaseBeats(this);
}

void ShowRunner::start()
{
    qDebug() << "ShowRunner started";
}

void ShowRunner::setPause(bool enable)
{
    // the beats went on during the pause: align them again
    if (enable == false)
        m_beatSyncNeeded = true;

    foreach (const RunningItem &item, m_runningQueue)
        item.m_function->setPause(enable);
}

void ShowRunner::stop()
{
    m_elapsedTime = 0;
    m_elapsedBeats = 0;
    m_currentTimeFunctionIndex = 0;
    m_currentBeatFunctionIndex = 0;

    while (m_runningQueue.isEmpty() == false)
        stopItem(m_runningQueue.count() - 1);

    m_doc->masterTimer()->releaseBeats(this);
    qDebug() << "ShowRunner stopped";
}

FunctionParent ShowRunner::functionParent() const
{
    return FunctionParent(FunctionParent::Function, m_show->id());
}

bool ShowRunner::isQueued(Function *function) const
{
    foreach (const RunningItem &item, m_runningQueue)
    {
        if (item.m_function == function)
            return true;
    }

    return false;
}

void ShowRunner::setOwnBPM(int bpm)
{
    if (bpm == m_ownBPM)
        return;

    if (bpm == 0)
    {
        // keep going from here with the global beats
        m_elapsedBeats = (m_elapsedBeats / 1000) * 1000;
        m_lastBeatTime = m_elapsedTime;
        m_syncElapsedTime = m_elapsedTime;
        m_syncBeatsTime = m_elapsedTime;
        beatSynced = true;
        m_doc->masterTimer()->releaseBeats(this);
    }

    m_ownBPM = bpm;
    m_beatSyncNeeded = true;
}

void ShowRunner::releaseShowFunction(const ShowFunction *sf)
{
    for (int i = m_runningQueue.count() - 1; i >= 0; i--)
    {
        if (m_runningQueue.at(i).m_item == sf)
            stopItem(i);
    }

    for (int i = m_timeFunctions.count() - 1; i >= 0; i--)
    {
        if (m_timeFunctions.at(i) != sf)
            continue;
        m_timeFunctions.removeAt(i);
        if (i < m_currentTimeFunctionIndex)
            m_currentTimeFunctionIndex--;
    }

    for (int i = m_beatFunctions.count() - 1; i >= 0; i--)
    {
        if (m_beatFunctions.at(i) != sf)
            continue;
        m_beatFunctions.removeAt(i);
        if (i < m_currentBeatFunctionIndex)
            m_currentBeatFunctionIndex--;
    }
}

void ShowRunner::releaseFunction(quint32 id)
{
    for (int i = m_runningQueue.count() - 1; i >= 0; i--)
    {
        if (m_runningQueue.at(i).m_function->id() == id)
            m_runningQueue.removeAt(i);
    }
}

bool ShowRunner::beatsRunning() const
{
    return m_ownBPM > 0 || beatSynced;
}

quint32 ShowRunner::currentPosition(const Function *function) const
{
    if (function->tempoType() == Function::Time)
        return m_elapsedTime;

    // the beats are already calculated from the elapsed time
    if (m_ownBPM > 0)
        return m_elapsedBeats;

    // global beats advance one by one: estimate the position in between
    int beatDuration = qMax(1, m_doc->masterTimer()->beatTimeDuration());
    return m_elapsedBeats + qMin(quint32(999), ((m_elapsedTime - m_lastBeatTime) * 1000) / beatDuration);
}

qreal ShowRunner::itemIntensity(const RunningItem &item, quint32 position) const
{
    qreal level = 1.0;

    if (item.m_envelope)
    {
        if (item.m_fadeIn != Function::defaultSpeed() && item.m_fadeIn > 0 &&
            position < item.m_startTime + item.m_fadeIn)
        {
            level = position <= item.m_startTime ? 0.0 :
                    qreal(position - item.m_startTime) / qreal(item.m_fadeIn);
        }

        if (item.m_fadeOut != Function::defaultSpeed() && item.m_fadeOut > 0 &&
            position + item.m_fadeOut > item.m_endTime)
        {
            level = position >= item.m_endTime ? 0.0 :
                    qMin(level, qreal(item.m_endTime - position) / qreal(item.m_fadeOut));
        }
    }

    return level * m_intensityMap.value(item.m_track ? item.m_track->id() : Track::invalidId(), 1.0);
}

void ShowRunner::updateFades()
{
    for (int i = 0; i < m_runningQueue.count(); i++)
    {
        RunningItem &item = m_runningQueue[i];
        if (item.m_envelope == false)
            continue;

        // items sharing the same Function share the intensity
        // control too, so the brightest one takes precedence
        qreal intensity = 0;
        foreach (const RunningItem &other, m_runningQueue)
        {
            if (other.m_function == item.m_function)
                intensity = qMax(intensity, itemIntensity(other, currentPosition(other.m_function)));
        }

        if (intensity == item.m_intensity)
            continue;

        item.m_intensity = intensity;
        item.m_function->adjustAttribute(intensity, item.m_overrideId);
    }
}

void ShowRunner::stopItem(int index)
{
    RunningItem item = m_runningQueue.takeAt(index);
    Function *f = item.m_function;

    // another item still needs this Function running
    if (isQueued(f))
        return;

    if (item.m_fadeOut != Function::defaultSpeed())
    {
        // the envelope is already over: don't add the original fade out to it
        if (item.m_envelope)
            f->setOverrideFadeOutSpeed(0);
        else
            f->setOverrideFadeOutSpeed(nativeFade(f, item.m_fadeOut));
    }

    f->stop(functionParent());

    // the Function has been started by something else too, and
    // it keeps running: give back the control of its intensity
    if (f->stopped() == false)
    {
        f->adjustAttribute(1.0, item.m_overrideId);
        f->releaseAttributeOverride(item.m_overrideId);
    }
}

uint ShowRunner::nativeFade(const Function *function, uint fade) const
{
    // Audio and Video fades are always in milliseconds
    if (fade != Function::defaultSpeed() && function->tempoType() == Function::Beats &&
        (function->type() == Function::AudioType || function->type() == Function::VideoType))
            return Function::beatsToTime(fade, m_doc->masterTimer()->beatTimeDuration());

    return fade;
}

void ShowRunner::startShowFunction(ShowFunction *sf, Function *f, quint32 startTime)
{
    RunningItem item;
    item.m_item = sf;
    item.m_function = f;
    item.m_track = NULL;
    item.m_startTime = sf->startTime();
    item.m_endTime = sf->startTime() + sf->duration(m_doc);
    item.m_stopTime = item.m_endTime;
    item.m_fadeIn = Function::defaultSpeed();
    item.m_fadeOut = Function::defaultSpeed();
    item.m_envelope = false;
    item.m_overrideId = Function::invalidAttributeId();
    item.m_intensity = 1.0;

    foreach (Track *track, m_show->tracks())
    {
        if (track->showFunctions().contains(sf))
        {
            item.m_track = track;
            break;
        }
    }

    if (ShowFunction::supportsFades(f->type()))
    {
        item.m_fadeIn = sf->fadeInSpeed();
        item.m_fadeOut = sf->fadeOutSpeed();
    }

    bool hasFadeIn = item.m_fadeIn != Function::defaultSpeed();
    bool hasFadeOut = item.m_fadeOut != Function::defaultSpeed();
    quint32 duration = item.m_endTime - item.m_startTime;

    // fades longer than the item don't make sense
    if (hasFadeOut)
        item.m_fadeOut = qMin(item.m_fadeOut, duration);
    if (hasFadeIn)
        item.m_fadeIn = qMin(item.m_fadeIn, duration - (hasFadeOut ? item.m_fadeOut : 0));

    uint overrideFadeIn = Function::defaultSpeed();
    uint overrideFadeOut = Function::defaultSpeed();

    if (hasFadeIn || hasFadeOut)
    {
        switch (f->type())
        {
            // These know how to fade as a whole. Let them stop earlier,
            // so that the fade out completes at the end of the item
            case Function::SceneType:
            case Function::AudioType:
            case Function::VideoType:
                if (hasFadeIn)
                    overrideFadeIn = nativeFade(f, item.m_fadeIn > startTime ? item.m_fadeIn - startTime : 0);
                if (hasFadeOut)
                {
                    overrideFadeOut = nativeFade(f, item.m_fadeOut);
                    item.m_stopTime = item.m_endTime - item.m_fadeOut;
                }
            break;

            // The speeds of all the others are about their steps, or
            // about the Functions they run: control the intensity instead
            default:
                item.m_envelope = true;
                // an EFX would add its own fade in to the one requested
                if (hasFadeIn && f->type() == Function::EFXType)
                    overrideFadeIn = 0;
            break;
        }
    }

    // The same Function can be used by more than one item, e.g. on
    // overlapping items on different tracks. A Function can run only once,
    // so if it is already running for another item it just keeps running,
    // and it will be stopped when the last of its items ends
    bool alreadyQueued = isQueued(f);
    foreach (const RunningItem &other, m_runningQueue)
    {
        if (other.m_function == f)
            item.m_overrideId = other.m_overrideId;
    }

    if (alreadyQueued == false)
    {
        // The Function has been stopped during this very tick by an item
        // which ends right here. It's going to be restarted by MasterTimer, which
        // must not reset the intensity requested below
        if (f->isRunning() && f->stopped())
            f->stop(functionParent(), true);

        item.m_intensity = itemIntensity(item, item.m_startTime + startTime);
        item.m_overrideId = f->requestAttributeOverride(Function::Intensity, item.m_intensity);

        f->start(m_doc->masterTimer(), functionParent(), startTime, overrideFadeIn, overrideFadeOut);
    }

    sf->setIntensityOverrideId(item.m_overrideId);
    m_runningQueue.append(item);
}

void ShowRunner::write(MasterTimer *timer)
{
    //qDebug() << Q_FUNC_INFO << "elapsed:" << m_elapsedTime << ", total:" << m_totalRunTime;

    // A Show can freely mix time-based and beat-based Functions on its
    // tracks (e.g. a beat-synced Chaser next to a Time-based Audio track),
    // regardless of the Show's own timeline display type. So beat tracking
    // must not depend on, nor gate, anything based on the Show's own
    // division: it only needs to run when this Show actually has beat-based
    // Functions to drive, and it must never block m_timeFunctions/m_elapsedTime
    // from progressing while waiting for the first beat to land.
    if (m_ownBPM > 0)
    {
        // This Show has its own BPM number, so its timeline is what drives
        // the beats and not the opposite: the position in beats comes from
        // the elapsed time, and beat 0 happens at time 0 with no wait
        m_elapsedBeats = quint32((quint64(m_elapsedTime) * m_ownBPM) / 60);

        if (m_beatSyncNeeded)
            timer->syncBeats(this, m_ownBPM, m_elapsedTime);
        m_beatSyncNeeded = false;
    }
    else if (m_beatFunctions.isEmpty() == false && timer->isBeat())
    {
        m_lastBeatTime = m_elapsedTime;

        if (beatSynced == false)
        {
            beatSynced = true;
            m_syncElapsedTime = m_elapsedTime;
            int syncBpm = timer->bpmNumber();
            m_syncBeatsTime = syncBpm > 0 ? Function::beatsToTime(m_elapsedBeats, 60000 / syncBpm) : 0;
            qDebug() << "Beat synced";
        }
        else
        {
            m_elapsedBeats += 1000;
        }
    }

    // Phase 1. Check if we need to stop some running Functions.
    // This is done before starting new ones, so that when an item ends
    // exactly where another item of the same Function begins, the Function
    // is stopped and started again (MasterTimer restarts it cleanly),
    // instead of the start being ignored and the stop winning.
    // It is done in reverse order for two reasons:
    // 1- m_runningQueue is not ordered by stop time
    // 2- to avoid messing up with indices when an entry is removed
    for (int i = m_runningQueue.count() - 1; i >= 0; i--)
    {
        const RunningItem &item = m_runningQueue.at(i);
        quint32 currTime = m_elapsedTime;
        if (item.m_function->tempoType() != Function::Time)
        {
            // a fade out can begin between two beats
            currTime = item.m_stopTime < item.m_endTime ? currentPosition(item.m_function) : m_elapsedBeats;
        }

        // if we passed the function stop time, stop it and
        // remove it from the running queue
        if (currTime >= item.m_stopTime)
            stopItem(i);
    }

    // Phase 2. Check all the Functions that need to be started
    // m_timeFunctions is ordered by startup time, so when we found an entry
    // with start time greater than m_elapsed, this phase is over
    bool startFunctionsDone = false;

    // check if there are time-based functions to start
    while (startFunctionsDone == false)
    {
        if (m_currentTimeFunctionIndex == m_timeFunctions.count())
            break;

        ShowFunction *sf = m_timeFunctions.at(m_currentTimeFunctionIndex);
        quint32 funcStartTime = sf->startTime();
        quint32 functionTimeOffset = 0;
        Function *f = m_doc->function(sf->functionID());
        if (f == nullptr)
        {
            m_currentTimeFunctionIndex++;
            continue;
        }

        // this should happen only when a Show is not started from 0
        if (m_elapsedTime > funcStartTime)
        {
            // a start time is not necessarily a multiple of the timer tick:
            // don't treat such a small delay as a start from the middle
            functionTimeOffset = m_elapsedTime - funcStartTime;
            if (functionTimeOffset < MasterTimer::tick())
                functionTimeOffset = 0;
            funcStartTime = m_elapsedTime;
        }
        if (m_elapsedTime >= funcStartTime)
        {
            startShowFunction(sf, f, functionTimeOffset);
            m_currentTimeFunctionIndex++;
        }
        else
            startFunctionsDone = true;
    }

    startFunctionsDone = false;

    // check if there are beat-based functions to start
    // (wait for the first real beat to land before considering any of
    // them, so m_elapsedBeats == 0 is not mistaken for "beat zero happened")
    while (startFunctionsDone == false && beatsRunning())
    {
        if (m_currentBeatFunctionIndex == m_beatFunctions.count())
            break;

        ShowFunction *sf = m_beatFunctions.at(m_currentBeatFunctionIndex);
        quint32 funcStartTime = sf->startTime();
        quint32 functionTimeOffset = 0;
        Function *f = m_doc->function(sf->functionID());
        if (f == nullptr)
        {
            m_currentBeatFunctionIndex++;
            continue;
        }

        // this should happen only when a Show is not started from 0
        if (m_elapsedBeats > funcStartTime)
        {
            functionTimeOffset = m_elapsedBeats - funcStartTime;
            if (m_ownBPM > 0 && functionTimeOffset <= (MasterTimer::tick() * m_ownBPM) / 60)
                functionTimeOffset = 0;
            funcStartTime = m_elapsedBeats;
        }
        if (m_elapsedBeats >= funcStartTime)
        {
            startShowFunction(sf, f, functionTimeOffset);
            m_currentBeatFunctionIndex++;
        }
        else
            startFunctionsDone = true;
    }

    updateFades();

    // Phase 3. Check if this is the end of the Show. A Show can mix
    // time-based and beat-based tracks, so it is only really over once
    // both the time-based and the beat-based timelines have completed.
    // While there are beat-based Functions but no beat has been detected
    // yet, the beat timeline hasn't even started, so it can't be "done".
    bool timeDone = m_elapsedTime >= m_totalRunTime;
    bool beatsDone = m_beatFunctions.isEmpty() ||
                      (beatsRunning() && m_elapsedBeats >= m_totalRunBeats);

    if (timeDone && beatsDone)
    {
        if (m_show != NULL)
            m_show->stop(functionParent());
        emit showFinished();
        return;
    }

    m_elapsedTime += MasterTimer::tick();

    // Report plain elapsed milliseconds: it advances smoothly on every
    // tick, and the UI scales it to a beat/bar position against the
    // current BPM (see ShowManager and TimeUtils.timeToBeatPosition()) so
    // it reacts immediately to live BPM changes.
    //
    // However, when the Show's own timeline is BPM based, m_elapsedTime is
    // real wall-clock time since the Show started, which includes however
    // long it took to wait for the first beat to sync (beat 0 is defined
    // by that sync moment, not by when the Show started) - reporting it
    // directly would make the cursor jump to an arbitrary, not
    // beat-aligned position the instant sync happens. Instead, report the
    // beat-zeroed resume position (m_syncBeatsTime) plus how much real
    // time has passed since the sync moment: this still advances smoothly
    // every tick (unlike reporting m_elapsedBeats directly, which only
    // moves in whole-beat jumps), while staying exactly beat-aligned at
    // the sync instant itself.
    if (m_show->timeDivisionType() == Show::Time || m_ownBPM > 0)
    {
        emit timeChanged(m_elapsedTime);
    }
    else if (beatSynced)
    {
        emit timeChanged(m_syncBeatsTime + (m_elapsedTime - m_syncElapsedTime));
    }
}

/************************************************************************
 * Intensity
 ************************************************************************/

void ShowRunner::adjustIntensity(qreal fraction, const Track *track)
{
    if (track == NULL)
        return;

    qDebug() << Q_FUNC_INFO << "Track ID: " << track->id() << ", val:" << fraction;
    m_intensityMap[track->id()] = fraction;

    for (int i = 0; i < m_runningQueue.count(); i++)
    {
        RunningItem &item = m_runningQueue[i];
        if (item.m_track != track)
            continue;

        item.m_intensity = itemIntensity(item, currentPosition(item.m_function));
        item.m_function->adjustAttribute(item.m_intensity, item.m_overrideId);
    }
}
