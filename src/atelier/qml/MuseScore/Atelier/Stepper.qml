/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Um número com − e +: "Compassos da ponte: [−] 4 [+]".
RowLayout {
    id: root

    property var view: null
    property int nav: 0
    property string label: ""
    property int value: 1
    property int from: 1
    property int to: 10
    property int step: 1

    Layout.fillWidth: true
    spacing: 6

    StyledTextLabel {
        Layout.fillWidth: true

        text: root.label
        horizontalAlignment: Text.AlignLeft
        wrapMode: Text.WordWrap
        maximumLineCount: 2
    }

    FlatButton {
        text: "−"
        minWidth: 0
        enabled: root.value > root.from
        accessible.name: qsTrc("atelier", "Menos: %1").arg(root.label)

        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0
        navigation.column: 0

        onClicked: root.value = Math.max(root.from, root.value - root.step)
    }

    StyledTextLabel {
        Layout.preferredWidth: 28

        text: root.value
        font: ui.theme.bodyBoldFont
        horizontalAlignment: Text.AlignHCenter
    }

    FlatButton {
        text: "+"
        minWidth: 0
        enabled: root.value < root.to
        accessible.name: qsTrc("atelier", "Mais: %1").arg(root.label)

        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0
        navigation.column: 1

        onClicked: root.value = Math.min(root.to, root.value + root.step)
    }
}
