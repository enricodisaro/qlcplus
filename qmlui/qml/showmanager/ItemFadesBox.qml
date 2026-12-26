/*
  Q Light Controller Plus
  ItemFadesBox.qml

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

import QtQuick
import QtQuick.Layouts

import org.qlcplus.classes 1.0
import "."

/** Editor of the fade times of the selected Show items. These
  * replace the ones of the original Functions, without changing them */
GridLayout
{
    id: fadesRoot
    columns: 3
    columnSpacing: 5
    rowSpacing: 5

    /** The ShowFunction references of the selected items */
    property var selectedItems: []

    /** The items that can have their own fades */
    property var editableItems:
    {
        var list = []
        for (var i = 0; i < selectedItems.length; i++)
        {
            if (selectedItems[i] && showManager.itemSupportsFades(selectedItems[i]))
                list.push(selectedItems[i])
        }
        return list
    }

    /** With a multiple selection, the first item gives the values displayed */
    property ShowFunction refItem: editableItems.length ? editableItems[0] : null
    property QLCFunction refFunction: refItem ? functionManager.getFunction(refItem.functionID) : null
    property bool isBeats: refFunction ? refFunction.tempoType === QLCFunction.Beats : false
    property bool canEdit: refItem && !refItem.locked ? true : false

    function setFade(isFadeIn, value)
    {
        for (var i = 0; i < editableItems.length; i++)
        {
            var item = editableItems[i]
            var func = functionManager.getFunction(item.functionID)

            // seconds and beats can't be mixed
            if (!func || (func.tempoType === QLCFunction.Beats) !== isBeats)
                continue

            if (isFadeIn)
                showManager.setShowItemFadeIn(item, value)
            else
                showManager.setShowItemFadeOut(item, value)
        }
    }

    component FadeSpin: CustomDoubleSpinBox
    {
        id: fadeSpin
        Layout.fillWidth: true
        realFrom: 0
        realTo: 3600
        realStep: fadesRoot.isBeats ? 0.5 : 0.1
        suffix: fadesRoot.isBeats ? qsTr(" beat") : "s"

        /** The current item value. -1 means "use the Function fade" */
        property int fade: -1
        signal fadeEdited(int newFade)

        function sync()
        {
            setValue(Math.round(Math.max(0, fade) / 10))
        }

        onFadeChanged: sync()
        Component.onCompleted: sync()
        onValueModified:
        {
            fadeEdited(value * 10)
            // the requested value could have been limited by the item duration
            sync()
        }
    }

    RobotoText { label: qsTr("Fade in") }

    CustomCheckBox
    {
        implicitWidth: UISettings.listItemHeight
        implicitHeight: implicitWidth
        enabled: canEdit
        checked: refItem ? refItem.fadeInSpeed !== -1 : false
        tooltip: qsTr("Use a fade in time for this item only")
        onClicked:
        {
            setFade(true, checked ? 0 : -1)
            checked = Qt.binding(function() { return refItem ? refItem.fadeInSpeed !== -1 : false })
        }
    }

    FadeSpin
    {
        enabled: canEdit && refItem.fadeInSpeed !== -1
        fade: refItem ? refItem.fadeInSpeed : -1
        onFadeEdited: (newFade) => setFade(true, newFade)
    }

    RobotoText { label: qsTr("Fade out") }

    CustomCheckBox
    {
        implicitWidth: UISettings.listItemHeight
        implicitHeight: implicitWidth
        enabled: canEdit
        checked: refItem ? refItem.fadeOutSpeed !== -1 : false
        tooltip: qsTr("Use a fade out time for this item only")
        onClicked:
        {
            setFade(false, checked ? 0 : -1)
            checked = Qt.binding(function() { return refItem ? refItem.fadeOutSpeed !== -1 : false })
        }
    }

    FadeSpin
    {
        enabled: canEdit && refItem.fadeOutSpeed !== -1
        fade: refItem ? refItem.fadeOutSpeed : -1
        onFadeEdited: (newFade) => setFade(false, newFade)
    }
}
