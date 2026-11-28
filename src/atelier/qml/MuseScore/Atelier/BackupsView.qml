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

// Aba "Backups": as cópias da obra (a cada proposta aceita, a cada 10 minutos e ao fechar), a pasta na nuvem e o restaurar.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 5000

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.bridge.refreshBackups()
        }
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
                text: root.bridge ? root.bridge.backupsNotice : ""
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Backups desta obra")
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "O Atelier guarda uma cópia a cada proposta aceita, a cada 10 minutos e ao fechar, sem mexer no seu arquivo.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                opacity: 0.7
            }

            FlatButton {
                Layout.fillWidth: true

                text: root.bridge && root.bridge.backupBusy ? qsTrc("atelier", "Fazendo o backup...") : qsTrc("atelier", "Fazer backup agora")
                accentButton: root.bridge && !root.bridge.backupBusy
                enabled: root.bridge && root.bridge.workId !== "" && !root.bridge.backupBusy

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart

                onClicked: root.bridge.backupFromPanel()
            }

            // Pasta na nuvem
            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Pasta na nuvem")
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
            }

            StyledTextLabel {
                Layout.fillWidth: true

                text: root.bridge && root.bridge.cloudFolder !== ""
                      ? root.bridge.cloudFolder
                      : qsTrc("atelier", "Nenhuma pasta escolhida. Os backups ficam só neste computador.")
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
                    navigation.row: root.navigationRowStart + 1

                    onClicked: root.bridge.chooseCloudFolder()
                }

                FlatButton {
                    visible: root.bridge && root.bridge.cloudFolder !== ""
                    text: qsTrc("atelier", "Tirar pasta")
                    minWidth: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 2

                    onClicked: root.bridge.setCloudFolder("")
                }

                FlatButton {
                    text: qsTrc("atelier", "Atualizar")
                    minWidth: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 3

                    onClicked: root.bridge.refreshBackups()
                }
            }

            // Mensagem da última ação (backup feito, restaurada, erro)
            StyledTextLabel {
                Layout.fillWidth: true

                visible: root.bridge && root.bridge.backupsStatus !== ""
                text: root.bridge ? root.bridge.backupsStatus : ""
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 5
            }

            StyledTextLabel {
                Layout.fillWidth: true

                visible: root.bridge && root.bridge.backupsInfo !== ""
                text: root.bridge ? root.bridge.backupsInfo : ""
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 6
                opacity: 0.7
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            Repeater {
                id: backupList

                model: root.bridge ? root.bridge.backups : []

                delegate: ColumnLayout {
                    id: copy

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 4

                    StyledTextLabel {
                        Layout.fillWidth: true

                        text: copy.modelData.previous ? qsTrc("atelier", "%1 (sessão anterior)").arg(copy.modelData.created) : copy.modelData.created
                        font: ui.theme.bodyBoldFont
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        maximumLineCount: 2
                    }

                    StyledTextLabel {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Motivo: %1 · %2").arg(copy.modelData.reason).arg(copy.modelData.size)
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WordWrap
                        maximumLineCount: 3
                        opacity: 0.7
                    }

                    StyledTextLabel {
                        Layout.fillWidth: true

                        visible: copy.modelData.sourceFile !== ""
                        text: qsTrc("atelier", "Arquivo: %1").arg(copy.modelData.sourceFile)
                        horizontalAlignment: Text.AlignLeft
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 2
                        opacity: 0.7
                    }

                    FlatButton {
                        text: qsTrc("atelier", "Restaurar")
                        minWidth: 0
                        accessible.name: qsTrc("atelier", "Restaurar o backup de %1").arg(copy.modelData.created)

                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 10 + copy.index

                        onClicked: root.bridge.restoreBackup(copy.modelData.id)
                    }

                    SeparatorLine {
                        Layout.fillWidth: true
                    }
                }
            }

            StyledTextLabel {
                Layout.fillWidth: true

                visible: backupList.count === 0
                text: root.bridge && root.bridge.workId === ""
                      ? qsTrc("atelier", "Abra uma partitura para ver os backups dela.")
                      : qsTrc("atelier", "Nenhum backup ainda. Aceite uma proposta ou toque em Fazer backup agora.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                opacity: 0.7
            }

            StyledTextLabel {
                Layout.fillWidth: true

                visible: backupList.count > 0
                text: qsTrc("atelier", "Restaurar cria uma cópia nova, ao lado da sua obra, e a abre em outra janela. Sua obra não é mexida.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 4
                opacity: 0.7
            }
        }
    }
}
