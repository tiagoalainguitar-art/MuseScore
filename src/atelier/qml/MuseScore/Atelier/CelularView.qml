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

// Ideias > Celular: parear o celular, ligar a rede de casa, ver se o servidor do celular está aberto e qual obra o celular mostra.
// O servidor do celular é um programa à parte (iniciar-celular.cmd): o painel só confere se ele responde, não o abre nem o fecha.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 1500

    // Enquanto esta parte está à vista, o painel confere o servidor do celular a cada 5 s.
    onVisibleChanged: {
        if (root.bridge) {
            root.bridge.watchCelular(root.visible)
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
                text: root.bridge ? root.bridge.celularNotice : ""
            }

            Lbl {
                text: qsTrc("atelier", "Ideias do celular")
                bold: true
            }

            Lbl {
                text: qsTrc("atelier", "Grave uma voz, tire uma foto ou escreva no celular: a ideia chega na aba Ideias. O celular e este computador precisam estar no mesmo Wi-Fi.")
                dim: true
                maximumLineCount: 6
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // Parear
            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Parear o celular")
                accentButton: true
                enabled: !!root.bridge && root.bridge.connected

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart

                onClicked: root.bridge.openCelularPairing()
            }

            Lbl {
                text: qsTrc("atelier", "Abre uma página no navegador com o QR code. Aponte a câmera do celular para ele. Nunca mostre o código dessa página a ninguém.")
                dim: true
                maximumLineCount: 6
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // Rede de casa
            CheckBox {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Usar a rede de casa")
                checked: !!root.bridge && root.bridge.celularRedeLocal
                enabled: !!root.bridge && root.bridge.connected

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 1

                onClicked: root.bridge.setCelularRedeLocal(!root.bridge.celularRedeLocal)
            }

            Lbl {
                text: qsTrc("atelier", "Ligada, qualquer aparelho do seu Wi-Fi que souber o código pode mandar ideias. Use só no Wi-Fi de casa, com senha.")
                dim: true
                maximumLineCount: 6
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // Servidor do celular
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Rectangle {
                    Layout.preferredWidth: 12
                    Layout.preferredHeight: 12
                    Layout.alignment: Qt.AlignTop | Qt.AlignHCenter
                    Layout.topMargin: 3

                    radius: 6
                    color: !!root.bridge && root.bridge.celularServidorLigado ? "#2E9E5B" : "#8A8F98"
                }

                Lbl {
                    text: qsTrc("atelier", "Servidor do celular: %1").arg(root.bridge ? root.bridge.celularServidor : "")
                    bold: true
                }
            }

            Lbl {
                text: !!root.bridge && root.bridge.celularServidorLigado
                      ? qsTrc("atelier", "Para parar, feche a janela do iniciar-celular.cmd.")
                      : qsTrc("atelier", "Para ligar, dê dois cliques em iniciar-celular.cmd, na pasta do Atelier, e deixe aquela janela aberta enquanto usar o celular. Para parar, feche a janela.")
                dim: true
                maximumLineCount: 8
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Conferir de novo")

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 2

                onClicked: root.bridge.refreshCelular()
            }

            SeparatorLine {
                Layout.fillWidth: true
            }

            // A obra aberta e o que a última ação fez
            Lbl {
                text: root.bridge ? root.bridge.celularObra : ""
                maximumLineCount: 6
            }

            Lbl {
                visible: !!root.bridge && root.bridge.celularStatus !== ""
                text: root.bridge ? root.bridge.celularStatus : ""
                bold: true
                maximumLineCount: 8
            }
        }
    }
}
