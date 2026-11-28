/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Aba "Caderno": as decisões da obra, que a IA lê em todo pedido.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 30

    property string decisionText: ""

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        // O tipo da obra: o cérebro escreve e confere de um jeito para orquestra e de outro para big band
        StyledTextLabel {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Tipo da obra")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Orquestra")
                accentButton: root.bridge && root.bridge.profile !== "bigband"
                enabled: root.bridge && root.bridge.workId !== ""
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 500
                navigation.column: 0

                onClicked: root.bridge.setProfile("orquestra")
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Big band")
                accentButton: root.bridge && root.bridge.profile === "bigband"
                enabled: root.bridge && root.bridge.workId !== ""
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 500
                navigation.column: 1

                onClicked: root.bridge.setProfile("bigband")
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        StyledTextLabel {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Decisões da obra")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
        }

        StyledTextLabel {
            Layout.fillWidth: true

            text: qsTrc("atelier", "O Atelier lembra destas decisões em todo pedido que você faz nesta obra.")
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            opacity: 0.7
        }

        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: decisionList

                anchors.fill: parent
                clip: true
                spacing: 6

                model: root.bridge ? root.bridge.decisions : []

                ScrollBar.vertical: StyledScrollBar {}

                delegate: RowLayout {
                    id: decision

                    required property var modelData
                    required property int index

                    width: ListView.view ? ListView.view.width - 12 : 0
                    spacing: 6

                    StyledTextLabel {
                        Layout.fillWidth: true

                        text: "• " + decision.modelData.text
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        maximumLineCount: -1
                    }

                    FlatButton {
                        Layout.alignment: Qt.AlignTop

                        icon: IconCode.DELETE_TANK
                        toolTipTitle: qsTrc("atelier", "Apagar decisão")
                        accessible.name: qsTrc("atelier", "Apagar decisão: %1").arg(decision.modelData.text)

                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 2 + decision.index

                        onClicked: root.bridge.removeDecision(decision.modelData.id)
                    }
                }
            }

            StyledTextLabel {
                anchors.centerIn: parent
                width: parent.width - 24

                visible: decisionList.count === 0
                text: qsTrc("atelier", "Nenhuma decisão ainda. Ex.: tema principal = trompas")
                wrapMode: Text.WordWrap
                maximumLineCount: 3
                opacity: 0.7
            }
        }

        StyledTextLabel {
            Layout.fillWidth: true

            visible: root.bridge && root.bridge.notebookNotice !== ""
            text: root.bridge ? root.bridge.notebookNotice : ""
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 4
        }

        TextInputField {
            id: decisionInput

            Layout.fillWidth: true

            hint: qsTrc("atelier", "Nova decisão")
            currentText: root.decisionText
            clearTextButtonVisible: true

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart

            onTextChanged: function(newTextValue) {
                root.decisionText = newTextValue
            }

            onAccepted: addButton.clicked(null)
        }

        FlatButton {
            id: addButton

            Layout.fillWidth: true

            text: qsTrc("atelier", "Adicionar ao caderno")
            enabled: root.bridge && root.bridge.workId !== ""

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 1

            onClicked: root.bridge.addDecision(root.decisionText)
        }

        Connections {
            target: root.bridge

            // O campo só é limpo depois que o cérebro gravou a decisão; se falhar, o texto fica.
            function onDecisionAdded() {
                root.decisionText = ""
            }
        }
    }
}
