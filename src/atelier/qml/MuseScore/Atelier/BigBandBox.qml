/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Aba Formação, caixa "Big band": a formação pronta (5 saxes, 4 trompetes, 4 trombones, piano, guitarra, baixo e bateria),
// a partitura nova de big band (o cérebro grava o arquivo e o MuseScore o abre) e o tipo da obra, que mostra a parte Big band
// na aba Compor.
ColumnLayout {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 0

    property bool formOpen: false
    property string title: ""
    property int measures: 32
    property string key: "Bb"
    property string meter: "4/4"
    property int tempo: 120
    property string bass: "contrabaixo"
    property bool guitar: true
    property string status: ""

    readonly property var keys: ["C", "F", "Bb", "Eb", "Ab", "Db", "G", "D", "A", "E", "Cm", "Fm", "Gm", "Dm", "Am", "Bbm", "Ebm"]
    readonly property var meters: ["4/4", "3/4", "2/2", "6/8", "5/4"]

    // A função do botão "Criar e abrir" (o teste da tela chama a mesma).
    function createScore() {
        root.status = ""
        root.bridge.newBigbandScore({ "titulo": root.title.trim() !== "" ? root.title.trim() : qsTrc("atelier", "Big band"), "compassos": root.measures,
                                      "tonalidade": root.key, "compasso": root.meter, "andamento": root.tempo,
                                      "baixo": root.bass, "guitarra": root.guitar })
    }

    function simpleModel(items) {
        const list = []
        for (let i = 0; i < items.length; ++i) {
            list.push({ "text": items[i], "value": items[i] })
        }
        return list
    }

    Layout.fillWidth: true
    spacing: 6

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "bbNew") {
                root.status = message
                if (ok) {
                    root.formOpen = false
                }
            } else if (key === "bbFormation" && !ok) {
                root.status = message
            } else if (key === "perfil" && !ok) {
                root.status = message
            }
        }
    }

    Lbl {
        text: qsTrc("atelier", "Big band")
        bold: true
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        FlatButton {
            text: qsTrc("atelier", "Usar a formação de big band")
            minWidth: 0
            enabled: !!root.bridge && root.bridge.connected
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart
            navigation.column: 0
            onClicked: {
                root.status = ""
                root.bridge.useBigbandFormation()
            }
        }

        FlatButton {
            text: qsTrc("atelier", "Nova partitura de big band")
            accentButton: root.formOpen
            minWidth: 0
            enabled: !!root.bridge && root.bridge.connected
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart
            navigation.column: 1
            onClicked: root.formOpen = !root.formOpen
        }

        FlatButton {
            visible: !!root.bridge && root.bridge.workId !== "" && root.bridge.profile !== "bigband"
            text: qsTrc("atelier", "Esta obra é de big band")
            minWidth: 0
            enabled: !!root.bridge && root.bridge.connected
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart
            navigation.column: 2
            onClicked: {
                root.status = ""
                root.bridge.setProfile("bigband")
            }
        }
    }

    Lbl {
        visible: !!root.bridge && root.bridge.profile === "bigband"
        text: qsTrc("atelier", "Esta obra é de big band: arranjar, baixo e bateria ficam em Compor > Big band.")
        dim: true
        maximumLineCount: 4
    }

    // Partitura nova
    ColumnLayout {
        Layout.fillWidth: true
        visible: root.formOpen
        spacing: 6

        TextBox {
            hint: qsTrc("atelier", "Título")
            value: root.title
            view: root
            nav: 1
            onValueChanged: root.title = value
        }

        Stepper {
            label: qsTrc("atelier", "Compassos")
            value: root.measures
            from: 4
            to: 400
            step: 4
            view: root
            nav: 2
            onValueChanged: root.measures = value
        }

        Stepper {
            label: qsTrc("atelier", "Andamento")
            value: root.tempo
            from: 40
            to: 320
            step: 10
            view: root
            nav: 3
            onValueChanged: root.tempo = value
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            StyledDropdown {
                id: keyPicker

                Layout.fillWidth: true
                Layout.preferredWidth: 60

                model: root.simpleModel(root.keys)
                currentIndex: root.keys.indexOf(root.key)

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 4
                navigation.column: 0

                onActivated: function(index, value) {
                    keyPicker.currentIndex = index
                    root.key = value
                }
            }

            StyledDropdown {
                id: meterPicker

                Layout.fillWidth: true
                Layout.preferredWidth: 60

                model: root.simpleModel(root.meters)
                currentIndex: root.meters.indexOf(root.meter)

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 4
                navigation.column: 1

                onActivated: function(index, value) {
                    meterPicker.currentIndex = index
                    root.meter = value
                }
            }
        }

        StyledDropdown {
            id: bassPicker

            Layout.fillWidth: true

            model: [{ "text": qsTrc("atelier", "Contrabaixo"), "value": "contrabaixo" }, { "text": qsTrc("atelier", "Baixo elétrico"), "value": "baixo_eletrico" }]
            currentIndex: root.bass === "baixo_eletrico" ? 1 : 0

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 5

            onActivated: function(index, value) {
                bassPicker.currentIndex = index
                root.bass = value
            }
        }

        CheckBox {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Com guitarra")
            checked: root.guitar
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 6
            onClicked: root.guitar = !root.guitar
        }

        FlatButton {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Criar e abrir")
            accentButton: true
            minWidth: 0
            enabled: !!root.bridge && root.bridge.connected && !root.bridge.workBusy
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 7
            onClicked: root.createScore()
        }
    }

    Lbl {
        visible: root.status !== ""
        text: root.status
        maximumLineCount: 6
    }
}
