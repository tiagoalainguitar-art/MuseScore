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
        id: atelierBridge
    }

    // Só para o teste automático (ver fork/LEIA-ME.md): abre numa aba e/ou com o painel mais estreito.
    Component.onCompleted: {
        if (atelierBridge.testTab >= 0) {
            tabBar.currentIndex = atelierBridge.testTab
        }
    }

    // Painel escondido (outra aba, por exemplo): manda uma versão final provisória ao cérebro, sem fechar a proposta.
    // Só com a janela viva: com o programa fechando não se mexe na partitura.
    onVisibleChanged: {
        if (!visible && Window.window && Window.window.visible) {
            atelierBridge.flushLearning()
        }
    }

    // "Mandar ao chat" (aba Ideias) preenche a caixa de pedido: mostra a aba Chat.
    Connections {
        target: atelierBridge

        function onIdeaSentToChat() {
            tabBar.currentIndex = 0
        }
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
            rightMargin: 12 + (atelierBridge.testWidth > 0 ? Math.max(0, root.width - atelierBridge.testWidth) : 0)
        }

        spacing: 8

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
                color: atelierBridge.connected ? "#2E9E5B" : "#C0392B"
            }

            StyledTextLabel {
                id: statusLabel

                Layout.fillWidth: true

                text: atelierBridge.statusText
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
        }

        // Obra sem arquivo: o caderno funciona, mas só fica guardado se a obra for salva
        StyledTextLabel {
            Layout.fillWidth: true

            visible: !atelierBridge.workSaved
            text: qsTrc("atelier", "Salve a obra para guardar o caderno.")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
        }

        // Cópia restaurada: divide o caderno e os backups com a obra original
        StyledTextLabel {
            Layout.fillWidth: true

            visible: atelierBridge.restoredNote !== ""
            text: atelierBridge.restoredNote
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        StyledTabBar {
            id: tabBar

            Layout.fillWidth: true
            spacing: 0

            StyledTabButton {
                text: qsTrc("atelier", "Chat")
                fillWidth: true
                font: isCurrent ? ui.theme.bodyBoldFont : ui.theme.bodyFont   // cinco abas cabem nos 300 px do painel

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 0
            }

            StyledTabButton {
                text: qsTrc("atelier", "Formação")
                fillWidth: true
                font: isCurrent ? ui.theme.bodyBoldFont : ui.theme.bodyFont   // cinco abas cabem nos 300 px do painel

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 1
            }

            StyledTabButton {
                text: qsTrc("atelier", "Caderno")
                fillWidth: true
                font: isCurrent ? ui.theme.bodyBoldFont : ui.theme.bodyFont   // cinco abas cabem nos 300 px do painel

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 2
            }

            StyledTabButton {
                text: qsTrc("atelier", "Ideias")
                fillWidth: true
                font: isCurrent ? ui.theme.bodyBoldFont : ui.theme.bodyFont   // cinco abas cabem nos 300 px do painel

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 3
            }

            StyledTabButton {
                text: qsTrc("atelier", "Backups")
                fillWidth: true
                font: isCurrent ? ui.theme.bodyBoldFont : ui.theme.bodyFont   // cinco abas cabem nos 300 px do painel

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 4
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true

            currentIndex: tabBar.currentIndex

            ChatView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 10
            }

            FormationView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 20
            }

            NotebookView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 30
            }

            IdeasView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 1000
            }

            BackupsView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 5000
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // Aceitar e Rejeitar valem para a proposta pendente e ficam visíveis em todas as abas
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Aceitar")
                enabled: atelierBridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 10000
                navigation.column: 0

                onClicked: atelierBridge.acceptProposal()
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Rejeitar")
                enabled: atelierBridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 10000
                navigation.column: 1

                onClicked: atelierBridge.rejectProposal()
            }
        }
    }
}
