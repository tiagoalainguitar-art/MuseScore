/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// As indicações de uma gravação (área Gravar): compasso e andamento ("da partitura" por padrão), balanço, tom e texto livre.
// Usado duas vezes: para a próxima gravação e para corrigir uma gravação já enviada. `edited` avisa cada mudança.
ColumnLayout {
    id: root

    property var view: null             // a tela (navegação por teclado)
    property int nav: 0
    property var defaults: ({})         // o que a partitura diz no ponto de inserção

    property string meter: ""           // "" = da partitura
    property string tempo: ""           // "", "lento", "médio", "rápido" ou "numero"
    property string tempoNumber: ""
    property string feel: ""            // "" = não sei
    property string key: ""             // "" = da partitura
    property string text: ""

    readonly property var meters: ["4/4", "3/4", "2/4", "6/8", "9/8", "12/8", "5/4", "2/2"]

    signal edited()

    function keyName(fifths, mode) {
        const major = { "-7": "Dó♭", "-6": "Sol♭", "-5": "Ré♭", "-4": "Lá♭", "-3": "Mi♭", "-2": "Si♭", "-1": "Fá", "0": "Dó",
                        "1": "Sol", "2": "Ré", "3": "Lá", "4": "Mi", "5": "Si", "6": "Fá♯", "7": "Dó♯" }
        const minor = { "-7": "Lá♭", "-6": "Mi♭", "-5": "Si♭", "-4": "Fá", "-3": "Dó", "-2": "Sol", "-1": "Ré", "0": "Lá",
                        "1": "Mi", "2": "Si", "3": "Fá♯", "4": "Dó♯", "5": "Sol♯", "6": "Ré♯", "7": "Lá♯" }
        if (fifths === undefined || fifths === null) {
            return ""
        }
        return mode === "menor" ? minor[String(fifths)] + " menor" : major[String(fifths)] + " maior"
    }

    // explicit: true manda todos os campos, com "da partitura" (ou texto vazio) nos que ficaram no padrão, para apagar o que a
    // gravação tinha guardado. false: só os campos dados.
    function body(explicit) {
        const h = {}
        if (root.meter !== "") {
            h.time_signature = root.meter
        } else if (explicit) {
            h.time_signature = "da partitura"
        }
        if (root.tempo === "numero") {
            const n = parseFloat(root.tempoNumber.replace(",", "."))
            if (!isNaN(n) && n > 0) {
                h.bpm = n
            } else if (explicit) {
                h.tempo = "da partitura"
            }
        } else if (root.tempo !== "") {
            h.tempo = root.tempo
        } else if (explicit) {
            h.tempo = "da partitura"
        }
        if (root.feel !== "") {
            h.feel = root.feel
        } else if (explicit) {
            h.feel = "auto"
        }
        if (root.key.trim() !== "") {
            h.key = root.key.trim()
        } else if (explicit) {
            h.key = "da partitura"
        }
        if (root.text.trim() !== "") {
            h.text = root.text.trim()
        } else if (explicit) {
            h.text = ""
        }
        return h
    }

    // Preenche com as indicações guardadas numa gravação (os campos de /v1/voz2/takes).
    function load(d) {
        d = d || {}
        root.meter = root.meters.indexOf(d.time_signature) >= 0 ? d.time_signature : ""
        if (d.bpm) {
            root.tempo = "numero"
            root.tempoNumber = String(d.bpm)
        } else {
            root.tempo = ["lento", "médio", "rápido"].indexOf(d.tempo) >= 0 ? d.tempo : ""
            root.tempoNumber = ""
        }
        root.feel = ["reto", "swing", "shuffle", "latino"].indexOf(d.feel) >= 0 ? d.feel : ""
        root.key = d.key || ""
        root.text = d.text || ""
        // o campo de texto deixa de seguir a propriedade quando alguém digita nele: escreve direto nele
        tempoBox.value = root.tempoNumber
        keyBox.value = root.key
        textBox.value = root.text
    }

    function clear() {
        root.load({})
        root.edited()
    }

    Layout.fillWidth: true
    spacing: 6

    StyledDropdown {
        id: meterPicker

        Layout.fillWidth: true

        model: {
            const list = [{ "text": root.defaults.time_signature ? qsTrc("atelier", "Compasso %1 (partitura)").arg(root.defaults.time_signature)
                                                                  : qsTrc("atelier", "Compasso: da partitura"), "value": "" }]
            for (let i = 0; i < root.meters.length; ++i) {
                list.push({ "text": root.meters[i], "value": root.meters[i] })
            }
            return list
        }
        currentIndex: root.meter === "" ? 0 : root.meters.indexOf(root.meter) + 1

        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0

        onActivated: function(index, value) {
            meterPicker.currentIndex = index
            root.meter = value
            root.edited()
        }
    }

    StyledDropdown {
        id: tempoPicker

        Layout.fillWidth: true

        model: [{ "text": root.defaults.bpm ? qsTrc("atelier", "Andamento %1 (partitura)").arg(Math.round(root.defaults.bpm))
                                            : qsTrc("atelier", "Andamento: da partitura"), "value": "" },
                { "text": qsTrc("atelier", "Lento"), "value": "lento" },
                { "text": qsTrc("atelier", "Médio"), "value": "médio" },
                { "text": qsTrc("atelier", "Rápido"), "value": "rápido" },
                { "text": qsTrc("atelier", "Um número…"), "value": "numero" }]
        currentIndex: ["", "lento", "médio", "rápido", "numero"].indexOf(root.tempo)

        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav + 1 : 0

        onActivated: function(index, value) {
            tempoPicker.currentIndex = index
            root.tempo = value
            root.edited()
        }
    }

    TextBox {
        id: tempoBox

        visible: root.tempo === "numero"
        hint: qsTrc("atelier", "Batidas por minuto, ex.: 72")
        view: root.view
        nav: root.nav + 2
        value: root.tempoNumber
        onValueChanged: root.tempoNumber = value
        onTextEditingFinished: root.edited()
    }

    StyledDropdown {
        id: feelPicker

        Layout.fillWidth: true

        model: [{ "text": qsTrc("atelier", "Balanço: não sei"), "value": "" }, { "text": qsTrc("atelier", "Reto"), "value": "reto" },
                { "text": qsTrc("atelier", "Swing"), "value": "swing" }, { "text": qsTrc("atelier", "Shuffle"), "value": "shuffle" },
                { "text": qsTrc("atelier", "Latino"), "value": "latino" }]
        currentIndex: ["", "reto", "swing", "shuffle", "latino"].indexOf(root.feel)

        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav + 3 : 0

        onActivated: function(index, value) {
            feelPicker.currentIndex = index
            root.feel = value
            root.edited()
        }
    }

    TextBox {
        id: keyBox

        hint: root.keyName(root.defaults.key_fifths, root.defaults.key_mode) !== ""
              ? qsTrc("atelier", "Tom (vazio: %1)").arg(root.keyName(root.defaults.key_fifths, root.defaults.key_mode))
              : qsTrc("atelier", "Tom, ex.: Ré menor")
        view: root.view
        nav: root.nav + 4
        value: root.key
        onValueChanged: root.key = value
        onTextEditingFinished: root.edited()
    }

    TextBox {
        id: textBox

        hint: qsTrc("atelier", "Em palavras, ex.: 12/8, blues lento")
        view: root.view
        nav: root.nav + 5
        value: root.text
        onValueChanged: root.text = value
        onTextEditingFinished: root.edited()
    }

    FlatButton {
        text: qsTrc("atelier", "Limpar as indicações")
        minWidth: 0
        visible: root.meter !== "" || root.tempo !== "" || root.feel !== "" || root.key !== "" || root.text !== ""
        navigation.panel: root.view ? root.view.navigationPanel : null
        navigation.row: root.view ? root.view.navigationRowStart + root.nav + 6 : 0
        onClicked: root.clear()
    }
}
