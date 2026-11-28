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

// Botões que escolhem uma parte de uma aba (por exemplo, "Ligar", "Harmonia"...). Quebram de linha quando o painel é estreito.
Flow {
    id: root

    property var model: []
    property int currentIndex: 0
    property NavigationPanel navigationPanel: null
    property int navigationRow: 0

    Layout.fillWidth: true
    spacing: 4

    Repeater {
        model: root.model

        delegate: FlatButton {
            id: button

            required property string modelData
            required property int index

            text: button.modelData
            accentButton: root.currentIndex === button.index
            minWidth: 0

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRow
            navigation.column: button.index

            onClicked: root.currentIndex = button.index
        }
    }
}
