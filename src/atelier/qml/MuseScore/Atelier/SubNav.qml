/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// As partes de uma aba: botões lado a lado (até 3) ou uma lista (mais de 3). Sempre uma linha só.
Item {
    id: root

    property var model: []
    property int currentIndex: 0
    property NavigationPanel navigationPanel: null
    property int navigationRow: 0

    signal picked(int index)

    implicitHeight: root.model.length > 3 ? 32 : Math.max(32, segmented.implicitHeight)

    function dropdownModel() {
        const list = []
        for (let i = 0; i < root.model.length; ++i) {
            list.push({ "text": root.model[i], "value": i })
        }
        return list
    }

    RowLayout {
        id: segmented

        anchors.fill: parent
        visible: root.model.length <= 3
        spacing: 4

        Repeater {
            model: root.model.length <= 3 ? root.model : []

            delegate: FlatButton {
                id: segment

                required property string modelData
                required property int index

                Layout.fillWidth: true

                text: segment.modelData
                accentButton: root.currentIndex === segment.index
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRow
                navigation.column: segment.index

                onClicked: root.picked(segment.index)
            }
        }
    }

    StyledDropdown {
        id: dropdown

        anchors.fill: parent
        visible: root.model.length > 3

        model: root.dropdownModel()
        currentIndex: root.currentIndex

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRow
        navigation.column: 0

        onActivated: function(index, value) {
            root.picked(index)
        }
    }
}
