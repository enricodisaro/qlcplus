/*
  Q Light Controller Plus
  mastertimer.cpp

  Copyright (C) Heikki Junnila
                Massimo Callegari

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

#include <QDebug>
#include <QSettings>
#include <QMutexLocker>

#if defined(WIN32) || defined(Q_OS_WIN)
#   include "mastertimer-win32.h"
#else
#   include <unistd.h>
#   include "mastertimer-unix.h"
#endif

#include "inputoutputmap.h"
#include "genericfader.h"
#include "mastertimer.h"
#include "dmxsource.h"
#include "function.h"
#include "universe.h"
#include "scene.h"
#include "doc.h"

#define MASTERTIMER_FREQUENCY "mastertimer/frequency"
#define LATE_TO_BEAT_THRESHOLD 25

/** The timer tick frequency in Hertz */
uint MasterTimer::s_frequency = 50;
uint MasterTimer::s_tick = 20;

//#define DEBUG_MASTERTIMER

#ifdef DEBUG_MASTERTIMER
quint64 ticksCount = 0;
#endif

/*****************************************************************************
 * Initialization
 *****************************************************************************/

MasterTimer::MasterTimer(Doc* doc)
    : QObject(doc)
    , d_ptr(new MasterTimerPrivate(this))
#if QT_VERSION < QT_VERSION_CHECK(5, 14, 0)
    , m_tickMutex(QMutex::Recursive)
#endif
    , m_stopAllFunctions(false)
    , m_stopping(false)
    , m_activeDefaultScene(Function::invalidId())
#if QT_VERSION < QT_VERSION_CHECK(5, 14, 0)
    , m_dmxSourceListMutex(QMutex::Recursive)
#endif
    , m_beatSourceType(None)
    , m_currentBPM(120)
    , m_beatTimeDuration(500)
    , m_beatRequested(false)
    , m_lastBeatOffset(0)
    , m_savedBeatSourceType(None)
    , m_savedBPM(120)
{
    Q_ASSERT(doc != NULL);
    Q_ASSERT(d_ptr != NULL);

    QSettings settings;
    QVariant var = settings.value(MASTERTIMER_FREQUENCY);
    if (var.isValid() == true)
        s_frequency = var.toUInt();

    s_tick = uint(double(1000) / double(s_frequency));
}

MasterTimer::~MasterTimer()
{
    if (d_ptr->isRunning() == true)
        stop();

    delete d_ptr;
    d_ptr = NULL;
}

void MasterTimer::start()
{
    Q_ASSERT(d_ptr != NULL);
    d_ptr->start();
}

void MasterTimer::stop()
{
    Q_ASSERT(d_ptr != NULL);
    m_stopping = true;
    stopAllFunctions();
    d_ptr->stop();

    /* After the timer thread has fully stopped, clear any remaining function
     * pointers to prevent dangling references if a function slipped through
     * the stopAllFunctions/startQueue race window. */
    QMutexLocker locker(&m_functionListMutex);
    m_functionList.clear();
    m_startQueue.clear();
    m_activeDefaultScene = Function::invalidId();
    m_stopping = false;
}

void MasterTimer::timerTick()
{
    Doc *doc = qobject_cast<Doc*> (parent());
    Q_ASSERT(doc != NULL);

    // This also serializes the ticks: on Windows they're fired by a thread pool,
    // so a new one begins even if the previous one is taking too long
    QMutexLocker tickLocker(&m_tickMutex);

#ifdef DEBUG_MASTERTIMER
    qDebug() << "[MasterTimer] *********** tick:" << ticksCount++ << "**********";
#endif

    switch (m_beatSourceType)
    {
        case Internal:
        {
            // work in nanoseconds, to not accumulate rounding errors: at 128 BPM
            // a beat lasts 468.75ms, and truncating it drifts by 0.4s in 4 minutes
            qint64 beatDuration = Q_INT64_C(60000000000) / m_currentBPM;
            qint64 elapsedTime = m_beatTimer.nsecsElapsed() + m_lastBeatOffset;
            //qDebug() << "Elapsed beat:" << elapsedTime;
            if (elapsedTime >= beatDuration)
            {
                // it's time to fire a beat
                m_beatRequested = true;

                // restart the time for the next beat, starting at a delta
                // time, otherwise it will generate an unpleasant drift
                //qDebug() << "Elapsed:" << elapsedTime << ", delta:" << elapsedTime - beatDuration;
                m_lastBeatOffset = (elapsedTime - beatDuration) % beatDuration;
                m_beatTimer.restart();

                // inform the listening classes that a beat is happening
                emit beat();
            }
        }
        break;
        case External:
        break;

        case None:
        default:
            m_beatRequested = false;
        break;
    }

    QList<Universe *> universes = doc->inputOutputMap()->claimUniverses();

    timerTickFunctions(universes);
    timerTickDMXSources(universes);

    // Wake up the universe threads straight from here. Going through a queued signal
    // would involve the event loop of the GUI thread, since this is where the Universe
    // objects live: the output would stutter every time the GUI is busy.
    foreach (Universe *universe, universes)
        universe->tick();

    doc->inputOutputMap()->releaseUniverses();

    m_beatRequested = false;

    //qDebug() << ">>>>>>>> MASTERTIMER TICK";
    emit tickReady();
}

uint MasterTimer::frequency()
{
    return s_frequency;
}

uint MasterTimer::tick()
{
    return s_tick;
}

/*****************************************************************************
 * Functions
 *****************************************************************************/

void MasterTimer::startFunction(Function* function)
{
    if (function == NULL)
        return;

    QMutexLocker locker(&m_functionListMutex);
    if (m_startQueue.contains(function) == false)
        m_startQueue.append(function);
}

void MasterTimer::stopAllFunctions()
{
    m_stopAllFunctions = true;

    /* Wait until all functions have been stopped */
    while (runningFunctions() > 0)
    {
#if defined(WIN32) || defined(Q_OS_WIN)
        Sleep(10);
#else
        usleep(10000);
#endif
    }

    m_stopAllFunctions = false;
}

void MasterTimer::fadeAndStopAll(int timeout)
{
    if (timeout)
    {
        Doc *doc = qobject_cast<Doc*> (parent());
        Q_ASSERT(doc != NULL);

        QList<Universe *> universes = doc->inputOutputMap()->claimUniverses();
        foreach (Universe *universe, universes)
            universe->setFaderFadeOut(timeout);

        doc->inputOutputMap()->releaseUniverses();
    }

    // At last, stop all functions
    stopAllFunctions();
}

void MasterTimer::detachFunction(Function *function)
{
    if (function == NULL)
        return;

    // wait for the tick in progress, if any, and hold the next one
    QMutexLocker tickLocker(&m_tickMutex);

    {
        QMutexLocker locker(&m_functionListMutex);
        m_startQueue.removeAll(function);
    }

    if (m_functionList.removeAll(function) > 0)
    {
        Doc *doc = qobject_cast<Doc*> (parent());
        Q_ASSERT(doc != NULL);

        QList<Universe *> universes = doc->inputOutputMap()->claimUniverses();
        function->stop(FunctionParent::master());
        function->postRun(this, universes);
        doc->inputOutputMap()->releaseUniverses();

        emit functionStopped(function->id());
        emit functionListChanged();
    }

    if (m_activeDefaultScene == function->id())
        m_activeDefaultScene = Function::invalidId();
}

#if QT_VERSION < QT_VERSION_CHECK(5, 14, 0)
QMutex *MasterTimer::tickMutex()
#else
QRecursiveMutex *MasterTimer::tickMutex()
#endif
{
    return &m_tickMutex;
}

int MasterTimer::runningFunctions() const
{
    return m_functionList.size();
}

void MasterTimer::updateDefaultScene()
{
    // leave everything stopped while a global stop is in progress
    if (m_stopAllFunctions || m_stopping)
        return;

    Doc *doc = qobject_cast<Doc*> (parent());
    Q_ASSERT(doc != NULL);

    if (doc->loadStatus() == Doc::Loading)
        return;

    quint32 sceneID = doc->defaultScene();
    if (sceneID == Function::invalidId() && m_activeDefaultScene == Function::invalidId())
        return;

    // A paused Show still counts as a running one
    bool showRunning = false;
    foreach (Function *f, m_functionList)
    {
        if (f->type() == Function::ShowType && f->stopped() == false)
        {
            showRunning = true;
            break;
        }
    }

    if (showRunning == false)
    {
        QMutexLocker locker(&m_functionListMutex);
        foreach (Function *f, m_startQueue)
        {
            if (f->type() == Function::ShowType && f->stopped() == false)
            {
                showRunning = true;
                break;
            }
        }
    }

    // Stop the Scene started here, either because a Show has
    // been started or because another Scene has been chosen
    if (m_activeDefaultScene != Function::invalidId() &&
        (showRunning || m_activeDefaultScene != sceneID))
    {
        Function *f = doc->function(m_activeDefaultScene);
        if (f != NULL)
            f->stop(FunctionParent(FunctionParent::DefaultScene, 0));
        m_activeDefaultScene = Function::invalidId();
    }

    if (showRunning || sceneID == Function::invalidId())
        return;

    Scene *scene = qobject_cast<Scene*> (doc->function(sceneID));
    // an empty Scene stops by itself right away: don't restart it forever
    if (scene == NULL || scene->hasContents() == false)
        return;

    FunctionParent source(FunctionParent::DefaultScene, 0);
    if (scene->isStartedBy(source) == false)
        scene->start(this, source);

    m_activeDefaultScene = sceneID;
}

void MasterTimer::timerTickFunctions(QList<Universe *> universes)
{
    updateDefaultScene();

    // List of m_functionList indices that should be removed at the end of this
    // function. The functions at the indices have been stopped.
    QList<int> removeList;

    bool functionListHasChanged = false;
    bool stoppedAFunction = true;
    bool firstIteration = true;

    while (stoppedAFunction)
    {
        stoppedAFunction = false;
        removeList.clear();

        for (int i = 0; i < m_functionList.size(); i++)
        {
            Function* function = m_functionList.at(i);

            if (function != NULL)
            {
                /* Run the function unless it's supposed to be stopped */
                if (function->stopped() == false && m_stopAllFunctions == false)
                {
                    if (firstIteration)
                        function->write(this, universes);
                }
                else
                {
                    // Clear function's parentList
                    if (m_stopAllFunctions)
                        function->stop(FunctionParent::master());
                    /* Function should be stopped instead */
                    function->postRun(this, universes);
                    //qDebug() << "[MasterTimer] Add function (ID: " << function->id() << ") to remove list ";
                    removeList << i; // Don't remove the item from the list just yet.
                    functionListHasChanged = true;
                    stoppedAFunction = true;

                    emit functionStopped(function->id());
                }
            }
        }

        // Remove functions that need to be removed AFTER all functions have been run
        // for this round. This is done separately to prevent a case when a function
        // is first removed and then another is added (chaser, for example), keeping the
        // list's size the same, thus preventing the last added function from being run
        // on this round. The indices in removeList are automatically sorted because the
        // list is iterated with an int above from 0 to size, so iterating the removeList
        // backwards here will always remove the correct indices.
        QListIterator <int> it(removeList);
        it.toBack();
        while (it.hasPrevious() == true)
            m_functionList.removeAt(it.previous());

        firstIteration = false;
    }

    // a Show could have ended right now: bring back the default
    // Scene during this very tick, without leaving any gap
    if (functionListHasChanged)
        updateDefaultScene();

    {
        QMutexLocker locker(&m_functionListMutex);
        while (m_startQueue.size() > 0)
        {
            QList<Function*> startQueue(m_startQueue);
            m_startQueue.clear();
            locker.unlock();

            foreach (Function* f, startQueue)
            {
                if (m_functionList.contains(f))
                {
                    f->postRun(this, universes);
                }
                else
                {
                    m_functionList.append(f);
                    functionListHasChanged = true;
                }
                f->preRun(this);
                f->write(this, universes);
                emit functionStarted(f->id());
            }

            locker.relock();
        }
    }

    if (functionListHasChanged)
        emit functionListChanged();
}

/****************************************************************************
 * DMX Sources
 ****************************************************************************/

void MasterTimer::registerDMXSource(DMXSource *source)
{
    Q_ASSERT(source != NULL);

    QMutexLocker lock(&m_dmxSourceListMutex);
    if (m_dmxSourceList.contains(source) == false)
        m_dmxSourceList.append(source);
}

void MasterTimer::unregisterDMXSource(DMXSource *source)
{
    Q_ASSERT(source != NULL);

    QMutexLocker lock(&m_dmxSourceListMutex);
    m_dmxSourceList.removeAll(source);
}

void MasterTimer::timerTickDMXSources(QList<Universe *> universes)
{
    /* Lock before accessing the DMX sources list. */
    QMutexLocker lock(&m_dmxSourceListMutex);

    foreach (DMXSource *source, m_dmxSourceList)
    {
        Q_ASSERT(source != NULL);

#ifdef DEBUG_MASTERTIMER
        qDebug() << "[MasterTimer] ticking DMX source" << i;
#endif

        /* Get DMX data from the source */
        source->writeDMX(this, universes);
    }
}

/*************************************************************************
 * Beats generation
 *************************************************************************/

void MasterTimer::setBeatSourceType(MasterTimer::BeatsSourceType type)
{
    QMutexLocker locker(&m_beatMutex);

    // a running Show is controlling the beats: apply this when it's done
    if (m_beatOwners.isEmpty() == false)
    {
        m_savedBeatSourceType = type;
        return;
    }

    if (type == m_beatSourceType)
        return;

    // alright, this causes a time drift of maximum 1ms per beat
    // but at the moment I am not looking for a better solution
    m_beatTimeDuration = 60000 / m_currentBPM;
    m_lastBeatOffset = 0;
    m_beatTimer.restart();

    m_beatSourceType = type;
}

MasterTimer::BeatsSourceType MasterTimer::beatSourceType() const
{
    return m_beatSourceType;
}

void MasterTimer::requestBpmNumber(int bpm)
{
    if (bpm <= 0)
        return;

    {
        QMutexLocker locker(&m_beatMutex);

        // a running Show is controlling the beats: apply this when it's done
        if (m_beatOwners.isEmpty() == false)
        {
            m_savedBPM = bpm;
            return;
        }

        if (bpm == m_currentBPM)
            return;

        m_currentBPM = bpm;
        m_beatTimeDuration = 60000 / m_currentBPM;
        m_lastBeatOffset = 0;
        m_beatTimer.restart();
    }

    emit bpmNumberChanged(bpm);
}

void MasterTimer::syncBeats(const void *owner, int bpm, quint32 position)
{
    if (bpm <= 0)
        return;

    bool bpmChanged = false;
    {
        QMutexLocker locker(&m_beatMutex);

        if (m_beatOwners.isEmpty())
        {
            m_savedBeatSourceType = m_beatSourceType;
            m_savedBPM = m_currentBPM;
        }
        if (m_beatOwners.contains(owner) == false)
            m_beatOwners.append(owner);

        bpmChanged = bpm != m_currentBPM;
        m_currentBPM = bpm;
        m_beatTimeDuration = 60000 / bpm;
        m_beatSourceType = Internal;

        qint64 beatDuration = Q_INT64_C(60000000000) / bpm;
        m_lastBeatOffset = (qint64(position) * 1000000) % beatDuration;
        m_beatTimer.restart();

        // the timeline is right on a beat: fire it during this very tick
        m_beatRequested = m_lastBeatOffset < qint64(tick()) * 1000000;
    }

    if (bpmChanged)
        emit bpmNumberChanged(bpm);
    if (m_beatRequested)
        emit beat();
}

void MasterTimer::releaseBeats(const void *owner)
{
    int bpm = 0;
    {
        QMutexLocker locker(&m_beatMutex);

        if (m_beatOwners.removeAll(owner) == 0 || m_beatOwners.isEmpty() == false)
            return;

        if (m_savedBPM != m_currentBPM)
            bpm = m_savedBPM;
        m_beatSourceType = m_savedBeatSourceType;
        m_currentBPM = m_savedBPM;
        m_beatTimeDuration = 60000 / m_currentBPM;
        m_lastBeatOffset = 0;
        m_beatTimer.restart();
    }

    if (bpm)
        emit bpmNumberChanged(bpm);
}

int MasterTimer::bpmNumber() const
{
    return m_currentBPM;
}

int MasterTimer::beatTimeDuration() const
{
    return m_beatTimeDuration;
}

int MasterTimer::timeToNextBeat() const
{
    return m_beatTimeDuration - int((m_beatTimer.nsecsElapsed() + m_lastBeatOffset) / 1000000);
}

int MasterTimer::nextBeatTimeOffset() const
{
    // get the time offset to the next beat
    int toNext = timeToNextBeat();
    // get the percentage of beat time passed
    int beatPercentage = (100 * toNext) / m_beatTimeDuration;

    // if a Function has been started within the first LATE_TO_BEAT_THRESHOLD %
    // of a beat, then it means it is "late" but there's
    // no need to wait a whole beat
    if (beatPercentage <= LATE_TO_BEAT_THRESHOLD)
        return toNext;

    // otherwise we're running early, so we should wait the
    // whole remaining time
    return -toNext;
}

bool MasterTimer::isBeat() const
{
    return m_beatRequested;
}

void MasterTimer::requestBeat()
{
    QMutexLocker locker(&m_beatMutex);

    // external beats are ignored while a running Show is controlling them
    if (m_beatOwners.isEmpty() == false)
        return;

    // forceful request of a beat, processed at
    // the next timerTick call
    m_beatRequested = true;
}
