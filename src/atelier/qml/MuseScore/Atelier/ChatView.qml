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

// Aba "Conversa": histórico da conversa, alternância Orquestrar/Editar, caixa de pedido e gasto do mês.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 10

    readonly property alias dictation: dictationBar   // só para o teste da tela

    // O ditado pode ter sido baixado em outra janela: confere ao abrir a Conversa.
    onVisibleChanged: {
        if (visible && root.bridge) {
            root.bridge.refreshDictation()
        }
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        // Histórico da conversa guardada no caderno da obra
        Item {
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListView {
                id: history

                anchors.fill: parent
                clip: true
                spacing: 8

                model: root.bridge ? root.bridge.messages : []

                ScrollBar.vertical: StyledScrollBar {}

                onCountChanged: Qt.callLater(function() { history.positionViewAtEnd() })

                delegate: Column {
                    id: message

                    required property var modelData

                    width: ListView.view ? ListView.view.width - 12 : 0
                    spacing: 2

                    StyledTextLabel {
                        width: parent.width
                        text: message.modelData.role === "tiago" ? qsTrc("atelier", "Você") : qsTrc("atelier", "Atelier")
                        font: ui.theme.bodyBoldFont
                        horizontalAlignment: Text.AlignLeft
                        opacity: message.modelData.pending === true ? 0.6 : 1
                    }

                    StyledTextLabel {
                        width: parent.width
                        text: message.modelData.text
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        maximumLineCount: -1
                        opacity: message.modelData.pending === true ? 0.6 : 1
                    }
                }
            }

            StyledTextLabel {
                anchors.centerIn: parent
                width: parent.width - 24

                visible: history.count === 0
                text: qsTrc("atelier", "Nenhuma conversa ainda. Selecione compassos e peça o que quiser.")
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                opacity: 0.7
            }
        }

        // Avisos da última proposta (referências, avisos, erros)
        StyledFlickable {
            id: noticeFlickable

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 110)

            visible: root.bridge && root.bridge.explanation !== ""

            contentWidth: width
            contentHeight: noticeLabel.implicitHeight

            StyledTextLabel {
                id: noticeLabel

                width: noticeFlickable.width

                text: root.bridge ? root.bridge.explanation : ""
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignTop
                wrapMode: Text.WordWrap
                maximumLineCount: -1
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // Orquestrar ou Editar
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Orquestrar")
                accentButton: root.bridge && root.bridge.mode === "orquestrar"
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart
                navigation.column: 0

                onClicked: root.bridge.mode = "orquestrar"
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Editar")
                accentButton: root.bridge && root.bridge.mode === "editar"
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart
                navigation.column: 1

                onClicked: root.bridge.mode = "editar"
            }
        }

        StyledTextLabel {
            Layout.fillWidth: true

            text: root.bridge && root.bridge.mode === "editar"
                  ? qsTrc("atelier", "Editar: a IA muda os compassos selecionados, nas pautas selecionadas.")
                  : qsTrc("atelier", "Orquestrar: a IA escreve as outras pautas a partir da seleção.")
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            opacity: 0.7
        }

        TextInputArea {
            id: commandInput

            Layout.fillWidth: true
            Layout.preferredHeight: 80

            hint: root.bridge && root.bridge.mode === "editar"
                  ? qsTrc("atelier", "Ex.: violinos uma oitava acima")
                  : qsTrc("atelier", "Ex.: orquestra pra cordas à la Debussy")
            currentText: root.bridge ? root.bridge.command : ""

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 1

            onTextChanged: function(newTextValue) {
                root.bridge.command = newTextValue
            }
        }

        // Ditado: o texto de uma gravação entra na caixa (sem enviar); sem o modelo, o botão para baixá-lo
        DictationBar {
            id: dictationBar

            bridge: root.bridge
            navigationPanel: root.navigationPanel
            navigationRowStart: root.navigationRowStart + 3

            onTranscribed: function(text) {
                const current = root.bridge.command.trim()
                root.bridge.command = current === "" ? text : current + " " + text
            }
        }

        FlatButton {
            Layout.fillWidth: true

            text: root.bridge && root.bridge.busy ? qsTrc("atelier", "Cancelar")
                  : (root.bridge && root.bridge.workBusy ? qsTrc("atelier", "Aguarde a outra ação terminar") : qsTrc("atelier", "Enviar"))
            accentButton: root.bridge && !root.bridge.workBusy
            enabled: root.bridge && (root.bridge.busy || (root.bridge.connected && !root.bridge.workBusy))

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 2

            onClicked: {
                if (root.bridge.busy) {
                    root.bridge.cancelRequest()
                } else {
                    root.bridge.sendSelection()
                }
            }
        }

        StyledTextLabel {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Gasto no mês: US$ %1").arg(root.bridge && root.bridge.monthSpend !== "" ? root.bridge.monthSpend : "—")
            horizontalAlignment: Text.AlignLeft
            opacity: 0.7
        }
    }
}
