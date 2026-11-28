/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Faixa amarela de aviso no topo de uma aba (a mensagem do cérebro, em português simples). Some quando não há aviso.
Rectangle {
    id: root

    property string text: ""
    property int lines: 6   // linhas visíveis no máximo

    Layout.fillWidth: true
    Layout.preferredHeight: visible ? label.implicitHeight + 16 : 0

    visible: root.text !== ""
    radius: 4
    color: "#FFF1C2"
    border.color: "#D4A72C"
    border.width: 1

    StyledTextLabel {
        id: label

        anchors {
            left: parent.left
            right: parent.right
            verticalCenter: parent.verticalCenter
            margins: 8
        }

        text: root.text
        color: "#4D3B00"
        horizontalAlignment: Text.AlignLeft
        wrapMode: Text.Wrap
        maximumLineCount: root.lines
    }
}
