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
import MuseScore.Atelier

Item {
    id: root

    property NavigationSection navigationSection: null
    property int navigationOrderStart: 0

    AtelierBridge {
        id: bridge
    }

    NavigationPanel {
        id: navPanel
        name: "AtelierPanel"
        section: root.navigationSection
        order: root.navigationOrderStart
        direction: NavigationPanel.Vertical
    }

    ColumnLayout {
        anchors {
            fill: parent
            margins: 12
        }

        spacing: 10

        // Indicador de conexão com o cérebro
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                id: statusDot

                Layout.preferredWidth: 12
                Layout.preferredHeight: 12
                Layout.alignment: Qt.AlignTop | Qt.AlignHCenter
                Layout.topMargin: 3

                radius: 6
                color: bridge.connected ? "#2E9E5B" : "#C0392B"
            }

            StyledTextLabel {
                id: statusLabel

                Layout.fillWidth: true

                text: bridge.statusText
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        StyledTextLabel {
            Layout.fillWidth: true

            text: qsTrc("atelier", "O que você quer?")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
        }

        TextInputArea {
            id: commandInput

            Layout.fillWidth: true
            Layout.preferredHeight: 90

            hint: qsTrc("atelier", "Ex.: orquestra pra cordas à la Debussy")
            currentText: bridge.command

            navigation.panel: navPanel
            navigation.row: 0

            onTextChanged: function(newTextValue) {
                bridge.command = newTextValue
            }
        }

        FlatButton {
            id: sendButton

            Layout.fillWidth: true

            text: qsTrc("atelier", "Enviar seleção")
            accentButton: true
            enabled: bridge.connected && !bridge.busy

            navigation.panel: navPanel
            navigation.row: 1

            onClicked: bridge.sendSelection()
        }

        FlatButton {
            id: cancelButton

            Layout.fillWidth: true

            visible: bridge.busy

            text: qsTrc("atelier", "Cancelar")

            navigation.panel: navPanel
            navigation.row: 2

            onClicked: bridge.cancelRequest()
        }

        StyledFlickable {
            id: explanationFlickable

            Layout.fillWidth: true
            Layout.fillHeight: true

            contentWidth: width
            contentHeight: explanationLabel.implicitHeight

            StyledTextLabel {
                id: explanationLabel

                width: explanationFlickable.width

                text: bridge.explanation
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignTop
                wrapMode: Text.WordWrap
                maximumLineCount: -1
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Aceitar")
                enabled: bridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 3
                navigation.column: 0

                onClicked: bridge.acceptProposal()
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Rejeitar")
                enabled: bridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 3
                navigation.column: 1

                onClicked: bridge.rejectProposal()
            }
        }
    }
}
