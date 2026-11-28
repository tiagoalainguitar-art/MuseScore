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
    property bool confirmFormation: false   // "A formação de agora será trocada pela de big band. Continuar?"

    // As tonalidades com o nome em português (o valor é o que o cérebro entende)
    readonly property var keys: [{ "text": "Dó maior", "value": "C" }, { "text": "Fá maior", "value": "F" }, { "text": "Si♭ maior", "value": "Bb" },
                                 { "text": "Mi♭ maior", "value": "Eb" }, { "text": "Lá♭ maior", "value": "Ab" }, { "text": "Ré♭ maior", "value": "Db" },
                                 { "text": "Sol maior", "value": "G" }, { "text": "Ré maior", "value": "D" }, { "text": "Lá maior", "value": "A" },
                                 { "text": "Mi maior", "value": "E" }, { "text": "Dó menor", "value": "Cm" }, { "text": "Fá menor", "value": "Fm" },
                                 { "text": "Sol menor", "value": "Gm" }, { "text": "Ré menor", "value": "Dm" }, { "text": "Lá menor", "value": "Am" },
                                 { "text": "Si♭ menor", "value": "Bbm" }, { "text": "Mi♭ menor", "value": "Ebm" }]
    readonly property var meters: ["4/4", "3/4", "2/2", "6/8", "5/4"]

    // A função do botão "Criar e abrir" (o teste da tela chama a mesma).
    function createScore() {
        root.status = ""
        root.bridge.newBigbandScore({ "titulo": root.title.trim() !== "" ? root.title.trim() : qsTrc("atelier", "Big band"), "compassos": root.measures,
                                      "tonalidade": root.key, "compasso": root.meter, "andamento": root.tempo,
                                      "baixo": root.bass, "guitarra": root.guitar })
    }

    function keyIndex(value) {
        for (let i = 0; i < root.keys.length; ++i) {
            if (root.keys[i].value === value) {
                return i
            }
        }
        return 0
    }

    // "Continuar" da confirmação (o teste da tela chama a mesma)
    function useFormation() {
        root.confirmFormation = false
        root.status = ""
        root.bridge.useBigbandFormation()
    }

    function confirmText() {
        const name = root.bridge ? root.bridge.bigbandFormationName() : ""
        let text = qsTrc("atelier", "A formação de agora será trocada pela de big band. Continuar?")
        if (name !== qsTrc("atelier", "Big band")) {
            text += "\n" + qsTrc("atelier", "Já existe uma formação “Big band”: ela fica como está, e a nova é guardada como “%1”.").arg(name)
        }
        return text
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
                root.confirmFormation = true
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

    // Confirmação antes de trocar a formação escolhida
    Lbl {
        visible: root.confirmFormation
        text: root.confirmFormation ? root.confirmText() : ""
        maximumLineCount: 6
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.confirmFormation
        spacing: 6

        FlatButton {
            Layout.fillWidth: true
            text: qsTrc("atelier", "Continuar")
            accentButton: true
            minWidth: 0
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 8
            navigation.column: 0
            onClicked: root.useFormation()
        }

        FlatButton {
            Layout.fillWidth: true
            text: qsTrc("atelier", "Agora não")
            minWidth: 0
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 8
            navigation.column: 1
            onClicked: root.confirmFormation = false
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
                Layout.preferredWidth: 130   // "Si♭ maior" inteiro em 220 px; a fórmula fica com o resto

                model: root.keys
                currentIndex: root.keyIndex(root.key)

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
