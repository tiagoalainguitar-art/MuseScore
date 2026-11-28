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

        function onTabRequested(index) {
            tabBar.currentIndex = index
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

        // Nove abas não cabem numa linha só nos 300 px do painel: os botões quebram de linha. `currentIndex` é a posição da
        // aba no StackLayout (as cinco primeiras mantêm o número de antes: Chat, Formação, Caderno, Ideias e Backups).
        Flow {
            id: tabBar

            property int currentIndex: 0

            Layout.fillWidth: true
            spacing: 4

            Repeater {
                model: [
                    { "label": qsTrc("atelier", "Chat"), "stack": 0 },
                    { "label": qsTrc("atelier", "Compor"), "stack": 5 },
                    { "label": qsTrc("atelier", "Formação"), "stack": 1 },
                    { "label": qsTrc("atelier", "Caderno"), "stack": 2 },
                    { "label": qsTrc("atelier", "Ideias"), "stack": 3 },
                    { "label": qsTrc("atelier", "Backups"), "stack": 4 }
                ]

                delegate: FlatButton {
                    id: tabButton

                    required property var modelData
                    required property int index

                    text: tabButton.modelData.label
                    accentButton: tabBar.currentIndex === tabButton.modelData.stack
                    minWidth: 0

                    navigation.panel: navPanel
                    navigation.row: 0
                    navigation.column: tabButton.index

                    onClicked: tabBar.currentIndex = tabButton.modelData.stack
                }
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

            ComporView {
                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 100
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // O que o Atelier está fazendo (uma ação longa de qualquer aba): o tempo passa e dá para parar de esperar
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            visible: atelierBridge.toolBusy

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Processando… %1 s
%2").arg(atelierBridge.toolSeconds).arg(atelierBridge.toolLabel)
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 4
            }

            FlatButton {
                text: qsTrc("atelier", "Cancelar")
                minWidth: 0

                navigation.panel: navPanel
                navigation.row: 9999
                navigation.column: 0

                onClicked: atelierBridge.cancelTool()
            }
        }

        // A explicação da proposta que está em vermelho (no Chat ela já aparece ali)
        StyledFlickable {
            id: proposalFlickable

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 90)

            visible: tabBar.currentIndex !== 0 && atelierBridge.explanation !== ""

            contentWidth: width
            contentHeight: proposalLabel.implicitHeight

            StyledTextLabel {
                id: proposalLabel

                width: proposalFlickable.width

                text: atelierBridge.explanation
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignTop
                wrapMode: Text.WordWrap
                maximumLineCount: -1
            }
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
