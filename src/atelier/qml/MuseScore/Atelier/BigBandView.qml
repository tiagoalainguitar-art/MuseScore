/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Aba Compor, parte "Big band" (só nas obras do tipo Big band): o arranjador de seções (um pedido como "drop 2 para saxs e
// trompetes" sobre a melodia selecionada), o baixo e a bateria. As cifras vêm dos acordes escritos na partitura. Tudo volta
// em vermelho (Aceitar ou Rejeitar), como as outras propostas.
ColumnLayout {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 0

    property string notice: ""
    property string info: ""              // o que o Atelier entendeu do pedido, as cifras lidas
    property var styles: null             // GET /v1/bigband/estilos

    // Arranjar
    property string command: ""
    property string chords: ""            // cifras escritas à mão (opcional; vazio: as da partitura)
    property string approach: ""          // "", "paralela" ou "diminuta"
    property var plan: null               // o que "O que entendi" devolveu para este pedido: o Arranjar reusa (a IA não é paga duas vezes)
    property string planCommand: ""       // o pedido a que o plano corresponde

    // Baixo
    property string bassStyle: "walking"
    property string bassInstrument: "contrabaixo"
    property bool bassHits: true
    property int bassSeed: 0

    // Bateria (o tempo é sempre a levada escrita de verdade: decisão do Tiago, sem barras)
    property string drumStyle: "swing"
    property int drumPhrase: 4
    property bool drumHits: true

    readonly property bool ready: !!root.bridge && root.bridge.connected && !root.bridge.workBusy

    function loadStyles() {
        if (root.bridge) {
            root.bridge.callTool("bbStyles", "GET", "/v1/bigband/estilos", {}, {})
        }
    }

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    // As funções dos botões (o teste da tela chama as mesmas).
    function understand() {
        root.call("bbUnderstand", "POST", "/v1/bigband/arranjar/entender", { "comando": root.command },
                  { "busy": true, "label": qsTrc("atelier", "Entendendo o pedido") })
    }

    function readChords() {
        root.call("bbChords", "POST", "/v1/bigband/cifras_da_partitura", {}, { "selection": "all" })
    }

    function arrange() {
        const body = { "comando": root.command, "cifras": root.chords, "aproximacao": root.approach, "lider": "" }
        if (root.plan !== null && root.planCommand === root.command) {
            body.plano = root.plan
        }
        root.call("bbArrange", "POST", "/v1/bigband/arranjar", body,
                  { "busy": true, "label": qsTrc("atelier", "Arranjando para a big band"), "selection": "range", "context": true, "apply": "proposal" })
    }

    function writeBass(another) {
        root.bassSeed = another ? root.bassSeed + 1 : 0
        root.call("bbBass", "POST", "/v1/bigband/baixo",
                  { "cifras": root.chords, "estilo": root.bassStyle, "instrumento": root.bassInstrument, "seguir_hits": root.bassHits, "semente": root.bassSeed },
                  { "busy": true, "label": qsTrc("atelier", "Escrevendo o baixo"), "selection": "range", "allParts": true, "context": true, "apply": "proposal" })
    }

    function writeDrums() {
        root.call("bbDrums", "POST", "/v1/bigband/bateria",
                  { "estilo": root.drumStyle, "notacao": "groove", "frase": root.drumPhrase, "seguir_hits": root.drumHits },
                  { "busy": true, "label": qsTrc("atelier", "Escrevendo a bateria"), "selection": "range", "allParts": true, "context": true, "apply": "proposal" })
    }

    function listModel(items) {
        const list = []
        for (let i = 0; items && i < items.length; ++i) {
            list.push({ "text": items[i].nome, "value": items[i].id })
        }
        return list
    }

    function indexOf(items, id) {
        for (let i = 0; items && i < items.length; ++i) {
            if (items[i].id === id) {
                return i
            }
        }
        return 0
    }

    Layout.fillWidth: true
    spacing: 8

    onVisibleChanged: {
        if (visible && root.styles === null) {
            root.loadStyles()
        }
    }

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "bbStyles") {
                if (ok) {
                    root.styles = data
                }
            } else if (key === "bbUnderstand") {
                root.notice = ok ? "" : message
                root.info = ok ? data.entendi : ""
                root.plan = ok ? data : null
                root.planCommand = ok ? root.command : ""
            } else if (key === "bbChords") {
                root.notice = ok ? (data.avisos && data.avisos.length > 0 ? data.avisos.join("\n") : "") : message
                if (ok) {
                    root.info = data.cifras !== "" ? qsTrc("atelier", "Cifras da partitura: %1").arg(data.cifras)
                                                   : qsTrc("atelier", "Não achei cifras na partitura. Escreva os acordes (Ctrl+K no MuseScore) ou digite-os no campo de cifras.")
                }
            } else if (key === "bbArrange" || key === "bbBass" || key === "bbDrums") {
                // Deu certo: a explicação (Entendi..., avisos) aparece embaixo, junto de Aceitar e Rejeitar.
                root.notice = ok ? "" : message
            }
        }
    }

    NoticeStrip {
        text: root.notice
    }

    Lbl {
        visible: root.info !== ""
        text: root.info
        bold: true
        maximumLineCount: 12
    }

    // ------------------------------------------------------------------------ Arranjar
    Lbl {
        text: qsTrc("atelier", "Arranjar")
        bold: true
    }

    Lbl {
        text: qsTrc("atelier", "Selecione os compassos da melodia, na pauta da melodia, e diga o que quer. As cifras vêm dos acordes escritos na partitura.")
        dim: true
        maximumLineCount: 6
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: 6

        TextBox {
            hint: qsTrc("atelier", "Ex.: drop 2 para saxs e trompetes")
            value: root.command
            view: root
            nav: 1
            onValueChanged: root.command = value
        }

        MicButton {
            bridge: root.bridge
            key: "dictationBigband"
            view: root
            nav: 2
            onTranscribed: function(text) {
                root.command = root.command.trim() === "" ? text : root.command.trim() + " " + text
            }
            onFailed: function(message) {
                root.notice = message
            }
        }
    }

    StyledDropdown {
        id: examplePicker

        Layout.fillWidth: true

        model: {
            const list = []
            const all = root.styles ? root.styles.exemplos : []
            for (let i = 0; i < all.length; ++i) {
                list.push({ "text": all[i], "value": all[i] })
            }
            return list
        }
        currentIndex: -1
        indeterminateText: qsTrc("atelier", "Exemplos de pedido")

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 3

        onActivated: function(index, value) {
            examplePicker.currentIndex = -1
            root.command = value
        }
    }

    StyledDropdown {
        id: approachPicker

        Layout.fillWidth: true

        model: [{ "text": qsTrc("atelier", "Passagem: padrão"), "value": "" },
                { "text": qsTrc("atelier", "Passagem: paralelas"), "value": "paralela" },
                { "text": qsTrc("atelier", "Passagem: acorde diminuto"), "value": "diminuta" }]
        currentIndex: 0

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 4

        onActivated: function(index, value) {
            approachPicker.currentIndex = index
            root.approach = value
        }
    }

    TextBox {
        hint: qsTrc("atelier", "Cifras (opcional), ex.: | Dm7 G7 | Cmaj7 |")
        value: root.chords
        view: root
        nav: 5
        onValueChanged: root.chords = value
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        Btn {
            text: qsTrc("atelier", "Ler as cifras da partitura")
            enabled: root.ready
            view: root
            nav: 6
            onClicked: root.readChords()
        }

        Btn {
            text: qsTrc("atelier", "O que entendi")
            enabled: root.ready && root.command.trim() !== ""
            view: root
            nav: 7
            onClicked: root.understand()
        }
    }

    Btn {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Arranjar")
        accentButton: true
        enabled: root.ready && root.command.trim() !== ""
        view: root
        nav: 8
        onClicked: root.arrange()
    }

    SeparatorLine {
        Layout.fillWidth: true
    }

    // ------------------------------------------------------------------------ Baixo
    Lbl {
        text: qsTrc("atelier", "Baixo")
        bold: true
    }

    Lbl {
        text: qsTrc("atelier", "Selecione os compassos (em qualquer pauta). O baixo segue as cifras e as convenções dos sopros.")
        dim: true
        maximumLineCount: 4
    }

    StyledDropdown {
        id: bassStylePicker

        Layout.fillWidth: true

        model: root.listModel(root.styles ? root.styles.baixo : [])
        currentIndex: root.indexOf(root.styles ? root.styles.baixo : [], root.bassStyle)

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 10

        onActivated: function(index, value) {
            bassStylePicker.currentIndex = index
            root.bassStyle = value
        }
    }

    StyledDropdown {
        id: bassInstrumentPicker

        Layout.fillWidth: true

        model: [{ "text": qsTrc("atelier", "Contrabaixo"), "value": "contrabaixo" }, { "text": qsTrc("atelier", "Baixo elétrico"), "value": "baixo_eletrico" }]
        currentIndex: root.bassInstrument === "baixo_eletrico" ? 1 : 0

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 11

        onActivated: function(index, value) {
            bassInstrumentPicker.currentIndex = index
            root.bassInstrument = value
        }
    }

    CheckBox {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Tocar junto as convenções (kicks) dos sopros")
        checked: root.bassHits
        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 12
        onClicked: root.bassHits = !root.bassHits
    }

    Flow {
        Layout.fillWidth: true
        spacing: 6

        Btn {
            text: qsTrc("atelier", "Escrever o baixo")
            accentButton: true
            enabled: root.ready
            view: root
            nav: 13
            onClicked: root.writeBass(false)
        }

        Btn {
            text: qsTrc("atelier", "Outra versão")
            enabled: root.ready
            view: root
            nav: 14
            onClicked: root.writeBass(true)
        }
    }

    SeparatorLine {
        Layout.fillWidth: true
    }

    // ------------------------------------------------------------------------ Bateria
    Lbl {
        text: qsTrc("atelier", "Bateria")
        bold: true
    }

    StyledDropdown {
        id: drumStylePicker

        Layout.fillWidth: true

        model: root.listModel(root.styles ? root.styles.bateria : [])
        currentIndex: root.indexOf(root.styles ? root.styles.bateria : [], root.drumStyle)

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 20

        onActivated: function(index, value) {
            drumStylePicker.currentIndex = index
            root.drumStyle = value
        }
    }

    StyledDropdown {
        id: drumPhrasePicker

        Layout.fillWidth: true

        model: [{ "text": qsTrc("atelier", "Virada a cada 4 compassos"), "value": 4 }, { "text": qsTrc("atelier", "Virada a cada 8 compassos"), "value": 8 }]
        currentIndex: root.drumPhrase === 8 ? 1 : 0

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 22

        onActivated: function(index, value) {
            drumPhrasePicker.currentIndex = index
            root.drumPhrase = value
        }
    }

    Lbl {
        text: qsTrc("atelier", "A bateria sai com a levada escrita em todos os compassos, mais as viradas e as convenções.")
        dim: true
        maximumLineCount: 4
    }

    CheckBox {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Marcar as convenções (kicks) dos sopros")
        checked: root.drumHits
        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 24
        onClicked: root.drumHits = !root.drumHits
    }

    Btn {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Escrever a bateria")
        accentButton: true
        enabled: root.ready
        view: root
        nav: 25
        onClicked: root.writeDrums()
    }
}
