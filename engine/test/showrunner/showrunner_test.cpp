/*
  Q Light Controller Plus - Test Unit
  showrunner_test.cpp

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
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#define private public
#define protected public
#include "universe.h"
#undef protected
#include "showrunner.h"
#include "mastertimer.h"
#include "inputoutputmap.h"
#undef private
#include "showfunction.h"
#include "fixture.h"
#include "show.h"
#include "track.h"
#include "scene.h"
#include "chaser.h"
#include "chaserstep.h"
#include "doc.h"
#include "showrunner_test.h"

void ShowRunner_Test::initTestCase()
{
    m_doc = new Doc(this);

    m_fixture = new Fixture(m_doc);
    m_fixture->setAddress(0);
    m_fixture->setUniverse(0);
    m_fixture->setChannels(1);
    QVERIFY(m_doc->addFixture(m_fixture));

    m_show = new Show(m_doc);
    m_doc->addFunction(m_show);
    m_scene = new Scene(m_doc);
    m_doc->addFunction(m_scene);
    m_track = new Track(m_scene->id());
    ShowFunction *sf = new ShowFunction(m_show->getLatestShowFunctionId());
    sf->setFunctionID(m_scene->id());
    sf->setStartTime(0);
    sf->setDuration(1000);
    m_track->addShowFunction(sf);
    m_show->addTrack(m_track);
}

void ShowRunner_Test::cleanupTestCase()
{
    delete m_doc;
}

void ShowRunner_Test::initRunner()
{
    ShowRunner runner(m_doc, m_show->id());
    QCOMPARE(runner.m_timeFunctions.count(), 1);
    QCOMPARE(runner.m_totalRunTime, quint32(1000));
}

void ShowRunner_Test::intensity()
{
    ShowRunner runner(m_doc, m_show->id());
    runner.adjustIntensity(0.5, m_track);
    QCOMPARE(runner.m_intensityMap[m_track->id()], 0.5);
}

void ShowRunner_Test::stopRunner()
{
    ShowRunner runner(m_doc, m_show->id());
    runner.m_elapsedTime = 500;
    runner.startShowFunction(m_track->showFunctions().first(), m_scene, 0);
    QCOMPARE(runner.m_runningQueue.count(), 1);
    runner.stop();
    QCOMPARE(runner.m_elapsedTime, quint32(0));
    QCOMPARE(runner.m_runningQueue.count(), 0);
    m_doc->masterTimer()->timerTick();
    m_doc->masterTimer()->timerTick();
}

Scene *ShowRunner_Test::createScene()
{
    Scene *scene = new Scene(m_doc);
    scene->setValue(m_fixture->id(), 0, 255);
    m_doc->addFunction(scene);
    return scene;
}

Show *ShowRunner_Test::createShow(quint32 fid1, quint32 start1, quint32 fid2, quint32 start2, bool sameTrack)
{
    Show *show = new Show(m_doc);
    m_doc->addFunction(show);

    Track *t1 = new Track(Function::invalidId(), show);
    show->addTrack(t1);
    Track *t2 = t1;
    if (sameTrack == false)
    {
        t2 = new Track(Function::invalidId(), show);
        show->addTrack(t2);
    }

    ShowFunction *sf1 = t1->createShowFunction(fid1);
    sf1->setStartTime(start1);
    sf1->setDuration(200);
    ShowFunction *sf2 = t2->createShowFunction(fid2);
    sf2->setStartTime(start2);
    sf2->setDuration(200);

    return show;
}

/* Run $show until $until ms and return the number of ticks in which
 * $scene was running, between $from and $to ms */
int ShowRunner_Test::runningTicks(Show *show, Scene *scene, quint32 from, quint32 to, quint32 until)
{
    // ShowRunner starts the Show items on the Doc's own MasterTimer
    MasterTimer *timer = m_doc->masterTimer();
    int ticks = 0;

    show->start(timer, FunctionParent::master());
    for (quint32 ms = 0; ms < until; ms += MasterTimer::tick())
    {
        timer->timerTick();
        if (ms >= from && ms < to && scene->isRunning())
            ticks++;
    }
    show->stop(FunctionParent::master());
    timer->timerTick();
    timer->timerTick();

    return ticks;
}

void ShowRunner_Test::sameFunctionConsecutiveItems()
{
    // one item ends exactly where the next one, of the same Function, begins:
    // the Function must keep running for the second item too
    Scene *scene = createScene();
    Show *show = createShow(scene->id(), 0, scene->id(), 200, true);
    quint32 tick = MasterTimer::tick();

    int expected = int(160 / tick);
    QCOMPARE(runningTicks(show, scene, 220, 380, 380), expected);
    QVERIFY(scene->isRunning() == false);
}

void ShowRunner_Test::sameFunctionOverlappingItems()
{
    // the same Function on two tracks, 0-200 and 100-300: it must keep
    // running until the last of its items ends
    Scene *scene = createScene();
    Show *show = createShow(scene->id(), 0, scene->id(), 100, false);
    quint32 tick = MasterTimer::tick();

    int expected = int(60 / tick);
    QCOMPARE(runningTicks(show, scene, 220, 280, 300), expected);
    QVERIFY(scene->isRunning() == false);
}

void ShowRunner_Test::differentFunctionsConsecutiveItems()
{
    // unchanged behaviour: the first Function stops, the second one runs
    Scene *scene1 = createScene();
    Scene *scene2 = createScene();
    Show *show = createShow(scene1->id(), 0, scene2->id(), 200, true);

    QCOMPARE(runningTicks(show, scene1, 240, 380, 380), 0);
    Show *show2 = createShow(scene1->id(), 0, scene2->id(), 200, true);
    QCOMPARE(runningTicks(show2, scene2, 220, 380, 380), int(160 / MasterTimer::tick()));
}

void ShowRunner_Test::beatItemsWhenStartingMidway()
{
    // at 30 BPM a beat lasts 2000ms, so starting at 10000ms means starting
    // at beat 5 (5000 in "beats as ms"). An item on beats 6-8 must still run,
    // one on beats 0-4 must not
    m_doc->inputOutputMap()->setBeatGeneratorType(InputOutputMap::Internal);
    m_doc->inputOutputMap()->setBpmNumber(30);

    Scene *early = createScene();
    early->setTempoType(Function::Beats);
    Scene *late = createScene();
    late->setTempoType(Function::Beats);

    Show *show = new Show(m_doc);
    m_doc->addFunction(show);
    Track *track = new Track(Function::invalidId(), show);
    show->addTrack(track);
    ShowFunction *sf1 = track->createShowFunction(early->id());
    sf1->setStartTime(0);
    sf1->setDuration(4000);
    ShowFunction *sf2 = track->createShowFunction(late->id());
    sf2->setStartTime(6000);
    sf2->setDuration(2000);

    ShowRunner runner(m_doc, show->id(), 10000);
    QCOMPARE(runner.m_elapsedBeats, quint32(5000));
    QCOMPARE(runner.m_beatFunctions.count(), 1);
    QCOMPARE(runner.m_beatFunctions.first()->functionID(), late->id());

    m_doc->inputOutputMap()->setBeatGeneratorType(InputOutputMap::Disabled);
}

/************************************************************************
 * Items deleted while the Show is running
 ************************************************************************/

Show *ShowRunner_Test::createSingleItemShow(quint32 fid, quint32 duration, ShowFunction **sf)
{
    Show *show = new Show(m_doc);
    m_doc->addFunction(show);
    Track *track = new Track(Function::invalidId(), show);
    show->addTrack(track);
    ShowFunction *item = track->createShowFunction(fid);
    item->setStartTime(0);
    item->setDuration(duration);
    if (sf)
        *sf = item;
    return show;
}

uchar ShowRunner_Test::tickAndGetLevel()
{
    m_doc->masterTimer()->timerTick();
    Universe *universe = m_doc->inputOutputMap()->universes().first();
    universe->processFaders(MasterTimer::tick());
    return uchar(universe->preGMValues().at(0));
}

void ShowRunner_Test::deleteRunningItem()
{
    Scene *scene = createScene();
    Show *show = createShow(scene->id(), 0, scene->id(), 1000, true);
    MasterTimer *timer = m_doc->masterTimer();

    show->start(timer, FunctionParent::master());
    for (int i = 0; i < 5; i++)
        timer->timerTick();
    QVERIFY(scene->isRunning());

    Track *track = show->tracks().first();
    QVERIFY(track->removeShowFunction(track->showFunctions().first(), true));
    timer->timerTick();
    QVERIFY(scene->isRunning() == false);
    QVERIFY(show->isRunning());

    show->stop(FunctionParent::master());
    timer->timerTick();
    QVERIFY(show->isRunning() == false);
}

void ShowRunner_Test::deletePendingItem()
{
    Scene *scene1 = createScene();
    Scene *scene2 = createScene();
    Show *show = createShow(scene1->id(), 0, scene2->id(), 300, true);
    MasterTimer *timer = m_doc->masterTimer();

    show->start(timer, FunctionParent::master());
    timer->timerTick();

    Track *track = show->tracks().first();
    QVERIFY(track->removeShowFunction(track->showFunctions().last(), true));

    for (int ms = 0; ms < 600; ms += MasterTimer::tick())
    {
        timer->timerTick();
        QVERIFY(scene2->isRunning() == false);
    }
    QVERIFY(show->isRunning() == false);
}

void ShowRunner_Test::deleteRunningTrack()
{
    Scene *scene1 = createScene();
    Scene *scene2 = createScene();
    Show *show = createShow(scene1->id(), 0, scene2->id(), 0, false);
    MasterTimer *timer = m_doc->masterTimer();

    show->start(timer, FunctionParent::master());
    timer->timerTick();
    QVERIFY(scene1->isRunning() && scene2->isRunning());

    QVERIFY(show->removeTrack(show->tracks().first()->id()));
    for (int i = 0; i < 3; i++)
        timer->timerTick();
    QVERIFY(scene1->isRunning() == false);
    QVERIFY(scene2->isRunning());

    show->stop(FunctionParent::master());
    timer->timerTick();
    timer->timerTick();
}

void ShowRunner_Test::deleteRunningFunction()
{
    Scene *scene = createScene();
    Show *show = createSingleItemShow(scene->id(), 1000, NULL);
    MasterTimer *timer = m_doc->masterTimer();

    show->start(timer, FunctionParent::master());
    timer->timerTick();
    QVERIFY(scene->isRunning());
    QCOMPARE(timer->runningFunctions(), 2);

    QVERIFY(m_doc->deleteFunction(scene->id()));
    QCOMPARE(timer->runningFunctions(), 1);
    for (int i = 0; i < 3; i++)
        timer->timerTick();

    show->stop(FunctionParent::master());
    timer->timerTick();
    QCOMPARE(timer->runningFunctions(), 0);
}

void ShowRunner_Test::deleteFunctionWaitingToStart()
{
    Scene *scene = createScene();
    MasterTimer *timer = m_doc->masterTimer();

    scene->start(timer, FunctionParent::master());
    QVERIFY(m_doc->deleteFunction(scene->id()));
    timer->timerTick();
    QCOMPARE(timer->runningFunctions(), 0);
}

void ShowRunner_Test::deleteRunningShow()
{
    Scene *scene = createScene();
    Show *show = createSingleItemShow(scene->id(), 1000, NULL);
    MasterTimer *timer = m_doc->masterTimer();

    show->start(timer, FunctionParent::master());
    timer->timerTick();
    QVERIFY(m_doc->deleteFunction(show->id()));
    timer->timerTick();
    QVERIFY(scene->isRunning() == false);
    QCOMPARE(timer->runningFunctions(), 0);
}

/************************************************************************
 * Item fades
 ************************************************************************/

void ShowRunner_Test::itemsSaveLoadAndCopy()
{
    Scene *scene = createScene();
    ShowFunction *sf = NULL;
    Show *show = createSingleItemShow(scene->id(), 5000, &sf);

    // default: nothing is saved, so projects not using fades don't change
    QCOMPARE(sf->fadeInSpeed(), Function::defaultSpeed());
    QByteArray data;
    {
        QXmlStreamWriter writer(&data);
        show->saveXML(&writer);
    }
    QVERIFY(data.contains("FadeIn") == false);
    QVERIFY(data.contains("OwnBPM") == false);

    sf->setFadeInSpeed(1200);
    sf->setFadeOutSpeed(0);
    data.clear();
    {
        QXmlStreamWriter writer(&data);
        show->saveXML(&writer);
    }

    Show loaded(m_doc);
    QXmlStreamReader reader(data);
    reader.readNextStartElement();
    QVERIFY(loaded.loadXML(reader));
    ShowFunction *lsf = loaded.tracks().first()->showFunctions().first();
    QCOMPARE(lsf->fadeInSpeed(), uint(1200));
    QCOMPARE(lsf->fadeOutSpeed(), uint(0));

    Show *copy = qobject_cast<Show *>(show->createCopy(m_doc));
    QVERIFY(copy != NULL);
    QCOMPARE(copy->tracks().first()->showFunctions().first()->fadeInSpeed(), uint(1200));
    QCOMPARE(copy->tracks().first()->showFunctions().first()->fadeOutSpeed(), uint(0));
}

void ShowRunner_Test::sceneItemFades()
{
    Scene *scene = createScene();
    scene->setFadeInSpeed(0);
    scene->setFadeOutSpeed(3000);
    ShowFunction *sf = NULL;
    Show *show = createSingleItemShow(scene->id(), 2000, &sf);
    sf->setFadeInSpeed(400);
    sf->setFadeOutSpeed(600);

    QMap<int, uchar> levels;
    show->start(m_doc->masterTimer(), FunctionParent::master());
    for (int ms = 0; ms <= 2200; ms += MasterTimer::tick())
        levels[ms] = tickAndGetLevel();

    QVERIFY2(levels[200] > 100 && levels[200] < 160, qPrintable(QString::number(levels[200])));
    QCOMPARE(levels[500], uchar(255));
    QCOMPARE(levels[1380], uchar(255));
    QVERIFY2(levels[1700] > 100 && levels[1700] < 160, qPrintable(QString::number(levels[1700])));
    // the fade out ends exactly where the item does
    QVERIFY2(levels[1940] > 0, qPrintable(QString::number(levels[1940])));
    QCOMPARE(levels[2040], uchar(0));

    // the original Function is untouched
    QCOMPARE(scene->fadeInSpeed(), uint(0));
    QCOMPARE(scene->fadeOutSpeed(), uint(3000));
    QVERIFY(show->isRunning() == false);
}

void ShowRunner_Test::chaserItemFades()
{
    Scene *scene = createScene();
    Chaser *chaser = new Chaser(m_doc);
    m_doc->addFunction(chaser);
    chaser->setDurationMode(Chaser::Common);
    chaser->setDuration(200);
    chaser->addStep(ChaserStep(scene->id()));

    ShowFunction *sf = NULL;
    Show *show = createSingleItemShow(chaser->id(), 2000, &sf);
    sf->setFadeInSpeed(400);
    sf->setFadeOutSpeed(600);

    QMap<int, uchar> levels;
    show->start(m_doc->masterTimer(), FunctionParent::master());
    for (int ms = 0; ms <= 2200; ms += MasterTimer::tick())
        levels[ms] = tickAndGetLevel();

    // the fades are about the whole item, no matter how many steps there are
    QVERIFY2(levels[0] < 10, qPrintable(QString::number(levels[0])));
    QVERIFY2(levels[200] > 110 && levels[200] < 145, qPrintable(QString::number(levels[200])));
    QCOMPARE(levels[600], uchar(255));
    QCOMPARE(levels[1380], uchar(255));
    QVERIFY2(levels[1700] > 110 && levels[1700] < 145, qPrintable(QString::number(levels[1700])));
    QCOMPARE(levels[2040], uchar(0));
}

void ShowRunner_Test::fadesOfConsecutiveItems()
{
    // two items of the same Function, one right after the other: the
    // second one must fade in from zero, without any flash
    Scene *scene = createScene();
    Chaser *chaser = new Chaser(m_doc);
    m_doc->addFunction(chaser);
    chaser->setDuration(5000);
    chaser->addStep(ChaserStep(scene->id()));

    Show *show = createShow(chaser->id(), 0, chaser->id(), 1000, true);
    foreach (ShowFunction *sf, show->tracks().first()->showFunctions())
    {
        sf->setDuration(1000);
        sf->setFadeInSpeed(400);
        sf->setFadeOutSpeed(400);
    }

    QMap<int, uchar> levels;
    show->start(m_doc->masterTimer(), FunctionParent::master());
    for (int ms = 0; ms <= 2100; ms += MasterTimer::tick())
        levels[ms] = tickAndGetLevel();

    for (int ms = 960; ms <= 1040; ms += MasterTimer::tick())
        QVERIFY2(levels[ms] < 35, qPrintable(QString("%1: %2").arg(ms).arg(levels[ms])));
    QCOMPARE(levels[1500], uchar(255));
    QCOMPARE(levels[2060], uchar(0));
}

void ShowRunner_Test::trackIntensityAndFades()
{
    // the track intensity and the item fades must be combined
    Scene *scene = createScene();
    Chaser *chaser = new Chaser(m_doc);
    m_doc->addFunction(chaser);
    chaser->setDuration(5000);
    chaser->addStep(ChaserStep(scene->id()));

    ShowFunction *sf = NULL;
    Show *show = createSingleItemShow(chaser->id(), 2000, &sf);
    sf->setFadeInSpeed(400);

    QMap<int, uchar> levels;
    show->start(m_doc->masterTimer(), FunctionParent::master());
    for (int ms = 0; ms <= 1000; ms += MasterTimer::tick())
    {
        if (ms == 100)
            show->adjustAttribute(0.5, 0);
        levels[ms] = tickAndGetLevel();
    }

    QVERIFY2(levels[200] > 50 && levels[200] < 75, qPrintable(QString::number(levels[200])));
    QVERIFY2(levels[800] >= 126 && levels[800] <= 129, qPrintable(QString::number(levels[800])));

    show->stop(FunctionParent::master());
    tickAndGetLevel();
    tickAndGetLevel();
}

/************************************************************************
 * BPM number of the Show
 ************************************************************************/

void ShowRunner_Test::ownBPM()
{
    InputOutputMap *ioMap = m_doc->inputOutputMap();
    MasterTimer *timer = m_doc->masterTimer();
    ioMap->setBeatGeneratorType(InputOutputMap::Internal);
    ioMap->setBpmNumber(90);

    Scene *scene = createScene();
    scene->setTempoType(Function::Beats);
    ShowFunction *sf = NULL;
    Show *show = createSingleItemShow(scene->id(), 2000, &sf);
    sf->setStartTime(4000); // beat 4

    show->setOwnBPM(5);
    QCOMPARE(show->ownBPM(), int(Show::MinBPM));
    show->setOwnBPM(120);
    QCOMPARE(show->ownBPM(), 120);

    // at 120 BPM beats 4 to 6 are between 2000 and 3000ms, with no wait for a beat
    int first = -1, last = -1;
    show->start(timer, FunctionParent::master());
    for (int ms = 0; ms <= 3200; ms += MasterTimer::tick())
    {
        timer->timerTick();
        if (ms == 0)
        {
            QCOMPARE(timer->bpmNumber(), 120);
            // changes made during the Show are applied later
            ioMap->setBpmNumber(100);
            QCOMPARE(timer->bpmNumber(), 120);
        }
        if (scene->isRunning())
        {
            if (first < 0)
                first = ms;
            last = ms;
        }
    }
    QCOMPARE(first, 2000);
    QVERIFY2(last >= 2960 && last <= 3000, qPrintable(QString::number(last)));
    QVERIFY(show->isRunning() == false);

    // the global settings are back
    QCOMPARE(timer->bpmNumber(), 100);
    QCOMPARE(timer->beatSourceType(), MasterTimer::Internal);

    // works even if the global beats are disabled
    ioMap->setBeatGeneratorType(InputOutputMap::Disabled);
    show->start(timer, FunctionParent::master(), 2500);
    timer->timerTick();
    timer->timerTick();
    QVERIFY(scene->isRunning());
    QCOMPARE(timer->beatSourceType(), MasterTimer::Internal);
    show->stop(FunctionParent::master());
    timer->timerTick();
    timer->timerTick();
    QCOMPARE(timer->beatSourceType(), MasterTimer::None);
}

void ShowRunner_Test::ownBPMSaveLoad()
{
    Show show(m_doc);
    for (int bpm : { 0, 128 })
    {
        show.setOwnBPM(bpm);
        QByteArray data;
        QXmlStreamWriter writer(&data);
        show.saveXML(&writer);

        Show loaded(m_doc);
        QXmlStreamReader reader(data);
        reader.readNextStartElement();
        QVERIFY(loaded.loadXML(reader));
        QCOMPARE(loaded.ownBPM(), bpm);
    }
}

/************************************************************************
 * Default Scene
 ************************************************************************/

void ShowRunner_Test::defaultScene()
{
    MasterTimer *timer = m_doc->masterTimer();
    Scene *defScene = createScene();
    Scene *scene = createScene();
    Show *show = createSingleItemShow(scene->id(), 200, NULL);

    timer->timerTick();
    QVERIFY(defScene->isRunning() == false);

    m_doc->setDefaultScene(defScene->id());
    timer->timerTick();
    QVERIFY(defScene->isRunning());

    // stopping it has no effect, as it must be always active
    defScene->stop(FunctionParent::master());
    timer->timerTick();
    timer->timerTick();
    QVERIFY(defScene->isRunning());

    // there must always be exactly one of the two running
    show->start(timer, FunctionParent::master());
    bool showDone = false;
    for (int i = 0; i < 20; i++)
    {
        timer->timerTick();
        QVERIFY2(defScene->isRunning() != show->isRunning(), qPrintable(QString("tick %1: %2").arg(i).arg(show->isRunning())));
        if (i > 0 && show->isRunning() == false)
            showDone = true;
    }
    QVERIFY(showDone);
    QVERIFY(defScene->isRunning());

    // a paused Show is still a running one
    show->start(timer, FunctionParent::master());
    timer->timerTick();
    show->setPause(true);
    for (int i = 0; i < 20; i++)
        timer->timerTick();
    QVERIFY(defScene->isRunning() == false);
    show->setPause(false);
    show->stop(FunctionParent::master());
    timer->timerTick();
    timer->timerTick();
    QVERIFY(defScene->isRunning());

    // switch to another Scene
    m_doc->setDefaultScene(scene->id());
    timer->timerTick();
    QVERIFY(defScene->isRunning() == false);
    QVERIFY(scene->isRunning());

    // delete it while running
    m_doc->deleteFunction(scene->id());
    QCOMPARE(m_doc->defaultScene(), Function::invalidId());
    timer->timerTick();
    QCOMPARE(timer->runningFunctions(), 0);
}

void ShowRunner_Test::defaultSceneSaveLoad()
{
    Scene *defScene = createScene();
    m_doc->setDefaultScene(defScene->id());

    QByteArray data;
    {
        QXmlStreamWriter writer(&data);
        m_doc->saveXML(&writer);
    }
    m_doc->setDefaultScene(Function::invalidId());

    Doc loaded(this);
    QXmlStreamReader reader(data);
    reader.readNextStartElement();
    QVERIFY(loaded.loadXML(reader));
    QCOMPARE(loaded.defaultScene(), defScene->id());

    // a missing Scene is ignored
    data.replace(QString("DefaultScene=\"%1\"").arg(defScene->id()).toUtf8(), "DefaultScene=\"98765\"");
    Doc loaded2(this);
    QXmlStreamReader reader2(data);
    reader2.readNextStartElement();
    QVERIFY(loaded2.loadXML(reader2));
    QCOMPARE(loaded2.defaultScene(), Function::invalidId());
}

/************************************************************************
 * Edits while the MasterTimer thread is running
 ************************************************************************/

void ShowRunner_Test::concurrentEditing()
{
    Scene *defScene = createScene();
    m_doc->setDefaultScene(defScene->id());
    m_doc->inputOutputMap()->startUniverses();
    m_doc->masterTimer()->start();

    QElapsedTimer elapsed;
    elapsed.start();
    int rounds = 0;
    while (elapsed.elapsed() < 6000)
    {
        Scene *scene = createScene();
        Chaser *chaser = new Chaser(m_doc);
        m_doc->addFunction(chaser);
        chaser->setDuration(20);
        for (int i = 0; i < 4; i++)
            chaser->addStep(ChaserStep(scene->id()));

        Show *show = new Show(m_doc);
        m_doc->addFunction(show);
        show->setOwnBPM(100 + rounds % 100);
        for (int t = 0; t < 3; t++)
        {
            Track *track = new Track(Function::invalidId(), show);
            show->addTrack(track);
            for (int i = 0; i < 10; i++)
            {
                ShowFunction *sf = track->createShowFunction(i % 2 ? scene->id() : chaser->id());
                sf->setStartTime(i * 20);
                sf->setDuration(60);
                sf->setFadeInSpeed(20);
                sf->setFadeOutSpeed(20);
            }
        }

        show->start(m_doc->masterTimer(), FunctionParent::master());
        for (int i = 0; i < 12; i++)
        {
            QThread::msleep(rounds % 5);
            show->adjustAttribute(qreal(i) / 12, i % 3);
            chaser->setDuration(20 + i);
            chaser->removeStep(0);
            chaser->addStep(ChaserStep(scene->id()));
            Track *track = show->tracks().first();
            if (track->showFunctions().count())
                track->removeShowFunction(track->showFunctions().at(track->showFunctions().count() / 2));
            if (i == 6)
                show->setPause(true);
            if (i == 7)
                show->setPause(false);
            if (i == 8)
                show->removeTrack(show->tracks().last()->id());
        }

        // delete everything while running, in a different order every time
        QList<quint32> ids = { scene->id(), chaser->id(), show->id() };
        for (int i = 0; i < 3; i++)
            QVERIFY(m_doc->deleteFunction(ids.at((i + rounds) % 3)));
        rounds++;
    }

    m_doc->masterTimer()->stop();
    m_doc->setDefaultScene(Function::invalidId());
    QVERIFY(rounds > 10);
}

QTEST_GUILESS_MAIN(ShowRunner_Test)
