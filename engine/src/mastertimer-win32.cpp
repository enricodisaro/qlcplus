/*
  Q Light Controller Plus
  mastertimer-win32.cpp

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

// Let's assume we have at least W2K (http://msdn.microsoft.com/en-us/library/Aa383745)
#ifndef _WIN32_WINNT
  #define _WIN32_WINNT 0x05000000
  #define _WIN32_WINDOWS 0x05000000
  #define WINVER 0x05000000
#endif

#include <QElapsedTimer>
#include <QDebug>

#include "mastertimer-win32.h"
#include "mastertimer.h"

/* These are missing from the older SDKs */
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
  #define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

/** The best resolution that can be requested to the system timer, in milliseconds */
#define TIMER_RESOLUTION_MS 1

/** Windows 11 goes back to the default timer resolution (about 15.6ms) when the
 *  windows of a process are minimized or covered. Opt out, since the lights have
 *  to run smoothly anyway. The function and the values are declared here because
 *  they are not available on all the supported SDKs and systems */
static void keepTimerResolution()
{
    struct PowerThrottlingState
    {
        ULONG Version;
        ULONG ControlMask;
        ULONG StateMask;
    };
    const int processPowerThrottling = 4;
    const ULONG executionSpeed = 0x1;
    const ULONG ignoreTimerResolution = 0x4;

    typedef BOOL (WINAPI *SetProcessInformationFunc)(HANDLE, int, LPVOID, DWORD);

    HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    if (kernel == NULL)
        return;

    SetProcessInformationFunc setInformation = reinterpret_cast<SetProcessInformationFunc>(
        reinterpret_cast<void *>(GetProcAddress(kernel, "SetProcessInformation")));
    if (setInformation == NULL)
        return;

    // the features in the control mask and not in the state mask are turned off
    PowerThrottlingState state = { 1, executionSpeed | ignoreTimerResolution, 0 };
    if (setInformation(GetCurrentProcess(), processPowerThrottling, &state, sizeof(state)) == FALSE)
    {
        // Windows 10 doesn't know the timer resolution flag (and doesn't need it)
        state.ControlMask = executionSpeed;
        setInformation(GetCurrentProcess(), processPowerThrottling, &state, sizeof(state));
    }
}

/****************************************************************************
 * MasterTimerPrivate
 ****************************************************************************/

MasterTimerPrivate::MasterTimerPrivate(MasterTimer* masterTimer)
    : QThread()
    , m_masterTimer(masterTimer)
    , m_stopEvent(CreateEventW(NULL, TRUE, FALSE, NULL))
    , m_run(false)
{
    Q_ASSERT(masterTimer != NULL);
}

MasterTimerPrivate::~MasterTimerPrivate()
{
    stop();
    if (m_stopEvent != NULL)
        CloseHandle(m_stopEvent);
}

void MasterTimerPrivate::start()
{
    if (isRunning())
        return;

    m_run = true;
    ResetEvent(m_stopEvent);
    QThread::start(QThread::TimeCriticalPriority);
}

void MasterTimerPrivate::stop()
{
    m_run = false;
    SetEvent(m_stopEvent);
    wait();
}

void MasterTimerPrivate::run()
{
    keepTimerResolution();

    // This affects the plugins too, since many of them wait
    // for a few milliseconds between two DMX frames
    const bool resolutionSet = timeBeginPeriod(TIMER_RESOLUTION_MS) == TIMERR_NOERROR;
    if (resolutionSet == false)
        qWarning() << Q_FUNC_INFO << "Unable to adjust system timer resolution.";

    // High resolution timers are available since Windows 10 1803
    HANDLE timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (timer == NULL)
        timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);
    if (timer == NULL)
        qWarning() << Q_FUNC_INFO << "Unable to create a timer:" << GetLastError();

    const qint64 tickTime = Q_INT64_C(1000000000) / m_masterTimer->frequency();

    QElapsedTimer clock;
    clock.start();

    // Every tick has its own place on the clock, so that the
    // delay of a tick doesn't add up to the next ones
    qint64 nextTick = tickTime;

    while (m_run)
    {
        const qint64 now = clock.nsecsElapsed();
        const qint64 remaining = nextTick - now;

        if (remaining > 0)
        {
            DWORD result = WAIT_FAILED;
            LARGE_INTEGER dueTime;
            // relative time, in units of 100ns
            dueTime.QuadPart = -qMax(remaining / 100, Q_INT64_C(1));

            if (timer != NULL && SetWaitableTimer(timer, &dueTime, 0, NULL, NULL, FALSE))
            {
                HANDLE handles[2] = { m_stopEvent, timer };
                result = WaitForMultipleObjects(2, handles, FALSE, INFINITE);
            }
            if (result == WAIT_FAILED)
                WaitForSingleObject(m_stopEvent, DWORD((remaining + 999999) / 1000000));

            if (m_run == false)
                break;
        }
        else if (remaining < -tickTime)
        {
            // Too late: skip the lost ticks, instead of running them all at once
            nextTick = now;
        }

        m_masterTimer->timerTick();
        nextTick += tickTime;
    }

    if (timer != NULL)
        CloseHandle(timer);
    if (resolutionSet)
        timeEndPeriod(TIMER_RESOLUTION_MS);
}
