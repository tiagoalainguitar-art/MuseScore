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

// Aba "Ideias": a caixa de ideias da obra (anotações de texto, gravações e fotos da pasta escolhida pelo compositor).
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 1000

    property string ideaText: ""

    // Ideias que chegam de fora (celular, nuvem) aparecem ao abrir a aba.
    onVisibleChanged: {
        if (visible && root.bridge) {
            root.bridge.refreshIdeas()
        }
    }

    function iconFor(media) {
        if (media === "audio") {
            return IconCode.MICROPHONE
        }
        return media === "foto" ? IconCode.CAMERA : IconCode.EDIT
    }

    StyledFlickable {
        id: flick

        anchors.fill: parent
        clip: true

        contentWidth: width
        contentHeight: column.implicitHeight

        ScrollBar.vertical: StyledScrollBar {}

        ColumnLayout {
            id: column

            width: flick.width - 12
            spacing: 8

            NoticeStrip {
                text: root.bridge ? root.bridge.ideasNotice : ""
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Ideias desta obra")
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Anotações, gravações e fotos que caem na sua pasta de ideias aparecem aqui.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                opacity: 0.7
            }

            // Pasta de ideias
            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Pasta de ideias")
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: root.bridge && root.bridge.ideasFolder !== "" ? root.bridge.ideasFolder : qsTrc("atelier", "Nenhuma pasta escolhida ainda.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WrapAnywhere
                maximumLineCount: 4
                opacity: 0.85
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                FlatButton {
                    text: qsTrc("atelier", "Escolher pasta")
                    minWidth: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart

                    onClicked: root.bridge.chooseIdeasFolder()
                }

                FlatButton {
                    visible: root.bridge && root.bridge.ideasFolder !== ""
                    text: qsTrc("atelier", "Tirar pasta")
                    minWidth: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 1

                    onClicked: root.bridge.setIdeasFolder("")
                }

                FlatButton {
                    text: qsTrc("atelier", "Atualizar")
                    minWidth: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 2

                    onClicked: root.bridge.refreshIdeas()
                }
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // Nova ideia de texto
            TextInputArea {
                id: ideaInput

                Layout.fillWidth: true
                Layout.preferredHeight: 80

                hint: qsTrc("atelier", "Nova ideia, em texto")
                currentText: root.ideaText

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 3

                onTextChanged: function(newTextValue) {
                    root.ideaText = newTextValue
                }
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Nova ideia de texto")
                enabled: root.bridge && root.bridge.ideasFolder !== ""

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 4

                onClicked: root.bridge.createIdea(root.ideaText)
            }

            // Mensagem da última ação (guardou, arquivou, erro)
            StyledTextLabel {
                Layout.fillWidth: true

                visible: root.bridge && root.bridge.ideasStatus !== ""
                text: root.bridge ? root.bridge.ideasStatus : ""
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 5
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // A lista
            Repeater {
                id: ideaList

                model: root.bridge ? root.bridge.ideas : []

                delegate: ColumnLayout {
                    id: idea

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 4

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 6

                        StyledIconLabel {
                            Layout.alignment: Qt.AlignTop

                            iconCode: root.iconFor(idea.modelData.media)
                        }

                        StyledTextLabel {
                            Layout.fillWidth: true

                            text: idea.modelData.mediaLabel + " · " + idea.modelData.kindLabel + " · " + idea.modelData.created
                            horizontalAlignment: Text.AlignLeft
                            wrapMode: Text.WordWrap
                            maximumLineCount: 2
                            opacity: 0.7
                        }
                    }

                    StyledTextLabel {
                        Layout.fillWidth: true

                        text: idea.modelData.title
                        font: ui.theme.bodyBoldFont
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 2
                    }

                    StyledTextLabel {
                        Layout.fillWidth: true

                        visible: idea.modelData.text !== ""
                        text: idea.modelData.text
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.Wrap
                        maximumLineCount: 4
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        FlatButton {
                            visible: idea.modelData.media === "texto"
                            text: qsTrc("atelier", "Mandar para a conversa")
                            minWidth: 0

                            navigation.panel: root.navigationPanel
                            navigation.row: root.navigationRowStart + 10 + idea.index * 2

                            onClicked: root.bridge.sendIdeaToChat(idea.modelData.id)
                        }

                        FlatButton {
                            text: qsTrc("atelier", "Arquivar")
                            minWidth: 0
                            accessible.name: qsTrc("atelier", "Arquivar a ideia: %1").arg(idea.modelData.title)

                            navigation.panel: root.navigationPanel
                            navigation.row: root.navigationRowStart + 11 + idea.index * 2

                            onClicked: root.bridge.archiveIdea(idea.modelData.id)
                        }
                    }

                    SeparatorLine {
                        Layout.fillWidth: true
                    }
                }
            }

            StyledTextLabel {
                Layout.fillWidth: true

                visible: ideaList.count === 0
                text: qsTrc("atelier", "Nenhuma ideia ainda. Escreva uma acima, ou grave uma nota de voz no celular e salve na pasta de ideias.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 5
                opacity: 0.7
            }
        }
    }

    Connections {
        target: root.bridge

        // O campo só é limpo depois que o cérebro guardou a ideia; se falhar, o texto fica.
        function onIdeaCreated() {
            root.ideaText = ""
        }
    }
}
