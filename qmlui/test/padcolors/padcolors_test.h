/*
  Q Light Controller Plus - Test Unit
  padcolors_test.h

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

#ifndef PADCOLORS_TEST_H
#define PADCOLORS_TEST_H

#include <QObject>

class VCTestEnv;
class PadPlugin;
class QLCInputProfile;
class VCButton;
class VCFrame;

class PadColors_Test final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void supportedChannels_data();
    void supportedChannels();
    void colors_data();
    void colors();
    void effects();

    void button();
    void customFeedback();
    void oldProjects();
    void automaticFeedback();
    void pages();
    void framePages();
    void disabledColors();
    void latePatch();
    void saveLoad();

private:
    void patch(const QString &profileName);
    VCButton *addButton(VCFrame *parent, quint32 channel, const QColor &color);

private:
    VCTestEnv *m_env;
    PadPlugin *m_plugin;
    QLCInputProfile *m_profile;
};

#endif
