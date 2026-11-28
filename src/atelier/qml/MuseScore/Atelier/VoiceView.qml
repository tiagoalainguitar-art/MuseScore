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

// Aba "Voz": uma melodia cantada ou assobiada vira notas; um áudio com um pedido; acordes de um áudio, de uma foto ou do
// que você digita; e o mapa da peça. Tudo o que escreve música volta como proposta em vermelho.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 3000

    property int section: 0
    property string notice: ""
    property string info: ""
    property var status: null

    // Origem
    property string audioPath: ""
    property string photoPath: ""

    // Destino
    property bool useSelected: false
    property string newInstrument: "violin"
    property string selText: ""

    // Melodia
    property string tempo: ""
    property string meter: "4/4"
    property int octaveShift: 0
    property bool saveIdea: false

    // Pedir
    property string voiceCommand: ""
    property bool useSelectionAsBase: false

    // Acordes
    property int chordSource: 0       // 0 áudio, 1 foto, 2 texto
    property string chordText: ""
    property bool spoken: false
    property int keyFifths: 0
    property bool withSymbols: true
    property string hint: ""

    // Mapa
    property var pieceMap: null
    property var sectionNames: ({})
    property string mapSummary: ""

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    function fileName(path) {
        const parts = path.split(/[\\/]/)
        return parts[parts.length - 1]
    }

    // Onde a música entra: numa pauta que já existe (a primeira selecionada) ou numa pauta nova
    function targetBody(forChords) {
        const part = root.useSelected ? root.bridge.targetPart() : ({})
        const target = {}
        if (part.token) {
            target.part = part.token
            if (part.instrument) {
                target.instrument = part.instrument
            }
            target.part_staves = part.staves
            target.start_measure = part.startMeasure
            target.start_index = part.startIndex
        } else {
            target.instrument = forChords ? "piano" : root.newInstrument   // acordes só entram no piano
            const range = root.bridge.targetPart()
            if (range.token) {
                target.start_measure = range.startMeasure
                target.start_index = range.startIndex
            }
        }
        return target
    }

    function instrumentModel() {
        const list = []
        const all = root.bridge ? root.bridge.instruments : []
        for (let i = 0; i < all.length; ++i) {
            list.push({ text: all[i].name, value: all[i].id })
        }
        return list
    }

    function chooseAudio() {
        const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha o áudio"), [qsTrc("atelier", "Áudio (*.wav *.mp3 *.flac *.ogg *.m4a *.aac *.opus)")])
        if (path !== "") {
            root.audioPath = path
        }
    }

    function choosePhoto() {
        const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha a foto"), [qsTrc("atelier", "Fotos (*.jpg *.jpeg *.png)")])
        if (path !== "") {
            root.photoPath = path
        }
    }

    function parsedTempo() {
        const value = parseFloat(root.tempo.replace(",", "."))
        return isNaN(value) ? null : value
    }

    function runMelody() {
        const body = { "audio": { "path": root.audioPath }, "time_signature": root.meter, "octave_shift": root.octaveShift,
                       "target": root.targetBody(), "work_id": root.bridge.workId, "save_idea": root.saveIdea }
        if (root.parsedTempo() !== null) {
            body.bpm = root.parsedTempo()
        }
        root.call("melody", "POST", "/v1/voice/melody", body,
                  { "busy": true, "label": qsTrc("atelier", "Ouvindo a melodia"), "context": true, "apply": "proposal" })
    }

    function runCommand() {
        const target = root.targetBody()
        const body = { "audio": { "path": root.audioPath }, "command": root.voiceCommand, "start_measure": target.start_measure || 1 }
        if (target.start_index !== undefined && target.start_index !== null) {
            body.start_index = target.start_index
        }
        if (root.parsedTempo() !== null) {
            body.bpm = root.parsedTempo()
        }
        const opts = { "busy": true, "label": qsTrc("atelier", "Ouvindo e entendendo o pedido"), "context": true, "formation": true, "apply": "proposal" }
        if (root.useSelectionAsBase) {
            opts.selection = "range"
            opts.selectionField = "existing"
        }
        root.call("command", "POST", "/v1/voice/command", body, opts)
    }

    function runChords() {
        const common = { "time_signature": root.meter, "target": root.targetBody(true), "work_id": root.bridge.workId, "save_idea": root.saveIdea,
                         "with_symbols": root.withSymbols }
        const opts = { "busy": true, "context": true, "apply": "proposal" }
        if (root.chordSource === 0) {
            const body = Object.assign({ "audio": { "path": root.audioPath }, "resolution": "auto" }, common)
            if (root.parsedTempo() !== null) {
                body.bpm = root.parsedTempo()
            }
            opts.label = qsTrc("atelier", "Ouvindo os acordes")
            root.call("chords", "POST", "/v1/voice/harmony/audio", body, opts)
        } else if (root.chordSource === 1) {
            opts.label = qsTrc("atelier", "Lendo a foto")
            root.call("chords", "POST", "/v1/voice/harmony/photo",
                      Object.assign({ "photo": { "path": root.photoPath }, "key_fifths": root.keyFifths, "hint": root.hint }, common), opts)
        } else {
            opts.label = qsTrc("atelier", "Montando os acordes")
            root.call("chords", "POST", "/v1/voice/harmony/text",
                      Object.assign({ "text": root.chordText, "spoken": root.spoken, "key_fifths": root.keyFifths }, common), opts)
        }
    }

    function runMap() {
        root.pieceMap = null
        root.call("map", "POST", "/v1/map", { "work_id": root.bridge.workId, "profile": root.bridge.profile === "bigband" ? "bigband" : "", "explain": true },
                  { "busy": true, "label": qsTrc("atelier", "Montando o mapa da peça"), "musicxml": true })
    }

    function saveSectionNames() {
        const sections = []
        const list = root.pieceMap.sections
        for (let i = 0; i < list.length; ++i) {
            const name = root.sectionNames[list[i].id] !== undefined ? root.sectionNames[list[i].id] : list[i].name
            sections.push({ "name": name, "start_measure": list[i].start_measure, "end_measure": list[i].end_measure })
        }
        root.call("mapSave", "PUT", "/v1/map", { "work_id": root.bridge.workId, "sections": sections }, {})
    }

    function linkSections(gap) {
        // Marca o fim da seção de antes e o começo da seção de depois e leva para a aba Compor
        let first = null
        let second = null
        const list = root.pieceMap.sections
        for (let i = 0; i < list.length; ++i) {
            if (list[i].name === gap.from_name) {
                first = list[i]
            }
            if (list[i].name === gap.to_name) {
                second = list[i]
            }
        }
        if (first === null || second === null) {
            return
        }
        root.bridge.selectMeasuresByNumber(Math.max(first.start_measure, first.end_measure - 3), first.end_measure)
        root.bridge.markTransition("a")
        root.bridge.selectMeasuresByNumber(second.start_measure, Math.min(second.end_measure, second.start_measure + 3))
        root.bridge.markTransition("b")
        root.bridge.showTransition()
    }

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.bridge.callTool("voiceStatus", "GET", "/v1/voice/status", {}, {})
        }
    }

    onSectionChanged: {
        root.notice = ""
        root.info = ""
    }

    // Só para o teste automático (ATELIER_AUTOTEST_SECAO): abre numa parte da aba
    Component.onCompleted: {
        if (root.bridge && root.bridge.testSection >= 0) {
            root.section = root.bridge.testSection
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.visible && root.bridge
        triggeredOnStart: true
        onTriggered: root.selText = root.bridge.selectionText()
    }

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "voiceStatus") {
                if (ok) {
                    root.status = data
                }
            } else if (key === "melody" || key === "command" || key === "chords") {
                root.notice = ok ? "" : message
            } else if (key === "map") {
                root.notice = ok ? "" : message
                root.pieceMap = ok ? data : null
                root.sectionNames = ({})
            } else if (key === "mapSave") {
                root.notice = ok ? "" : message
                root.info = ok ? qsTrc("atelier", "Nomes das seções guardados.") : ""
            }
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

            SubTabs {
                model: [qsTrc("atelier", "Melodia"), qsTrc("atelier", "Pedir"), qsTrc("atelier", "Acordes"), qsTrc("atelier", "Mapa")]
                currentIndex: root.section
                navigationPanel: root.navigationPanel
                navigationRow: root.navigationRowStart
                onCurrentIndexChanged: root.section = currentIndex
            }

            NoticeStrip {
                text: root.notice
            }

            Lbl {
                visible: root.info !== ""
                text: root.info
                bold: true
            }

            // ------------------------------------------------------------------------------------ Origem do áudio (Melodia, Pedir e Acordes do áudio)
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 0 || root.section === 1 || (root.section === 2 && root.chordSource === 0)
                spacing: 8

                Lbl {
                    text: root.section === 0 ? qsTrc("atelier", "Cante ou assobie uma melodia, grave no celular ou no gravador do Windows, e escolha o arquivo. O Atelier escreve as notas.")
                                             : (root.section === 1 ? qsTrc("atelier", "Escolha o áudio da melodia e escreva o que fazer com ela (\"violinos tocam isto\", \"orquestre para cordas\").")
                                                                   : qsTrc("atelier", "Escolha um áudio com os acordes (um violão ou um piano, por exemplo)."))
                    dim: true
                    maximumLineCount: 6
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Escolher o áudio")
                        accentButton: root.audioPath === ""
                        view: root
                        nav: 1
                        onClicked: root.chooseAudio()
                    }

                    Btn {
                        text: qsTrc("atelier", "Gravar (em breve)")
                        enabled: false
                        view: root
                        nav: 2
                    }
                }

                Lbl {
                    text: root.audioPath !== "" ? root.fileName(root.audioPath) : qsTrc("atelier", "Nenhum áudio escolhido.")
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 3
                }

                Lbl {
                    visible: root.status !== null && !root.status.ffmpeg
                    text: qsTrc("atelier", "Arquivos .m4a e .aac precisam de um programa extra no computador; se der erro, converta para .wav ou .mp3.")
                    dim: true
                    maximumLineCount: 4
                }
            }

            // ------------------------------------------------------------------------------------ Onde entra (Melodia, Pedir e Acordes)
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section !== 3
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Onde a música entra")
                    bold: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Numa pauta nova")
                        accentButton: !root.useSelected
                        view: root
                        nav: 3
                        onClicked: root.useSelected = false
                    }

                    Btn {
                        text: qsTrc("atelier", "Na pauta selecionada")
                        accentButton: root.useSelected
                        view: root
                        nav: 4
                        onClicked: root.useSelected = true
                    }
                }

                StyledDropdown {
                    id: instrumentPicker

                    Layout.fillWidth: true
                    visible: !root.useSelected && root.section !== 2

                    model: root.instrumentModel()
                    currentIndex: -1
                    indeterminateText: qsTrc("atelier", "Instrumento da pauta nova (violino)")

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 5

                    onActivated: function(index, value) {
                        instrumentPicker.currentIndex = index
                        root.newInstrument = value
                    }
                }

                Lbl {
                    text: root.selText !== "" ? qsTrc("atelier", "Selecionado: %1").arg(root.selText) : qsTrc("atelier", "A música começa no compasso 1. Para começar em outro lugar, selecione ali.")
                    dim: true
                    maximumLineCount: 4
                }

                // Andamento e compasso
                TextBox {
                    visible: root.section !== 2 || root.chordSource === 0
                    hint: qsTrc("atelier", "Andamento (opcional), ex.: 96")
                    view: root
                    nav: 6
                    value: root.tempo
                    onValueChanged: root.tempo = value
                }

                Lbl {
                    text: qsTrc("atelier", "Compasso")
                    bold: true
                }

                StyledDropdown {
                    id: meterPicker

                    Layout.fillWidth: true

                    model: [{ "text": "4/4", "value": "4/4" }, { "text": "3/4", "value": "3/4" }, { "text": "2/4", "value": "2/4" }, { "text": "6/8", "value": "6/8" }, { "text": "5/4", "value": "5/4" }]
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 7

                    onActivated: function(index, value) {
                        meterPicker.currentIndex = index
                        root.meter = value
                    }
                }
            }

            // ------------------------------------------------------------------------------------ Melodia
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 0
                spacing: 8

                Stepper {
                    label: qsTrc("atelier", "Subir ou descer oitavas")
                    value: root.octaveShift
                    from: -3
                    to: 3
                    view: root
                    nav: 10
                    onValueChanged: root.octaveShift = value
                }

                CheckBox {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Guardar também na caixa de ideias")
                    checked: root.saveIdea
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 11
                    onClicked: root.saveIdea = !root.saveIdea
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Escrever a melodia")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy && root.audioPath !== ""
                    view: root
                    nav: 12
                    onClicked: root.runMelody()
                }

                Lbl {
                    text: qsTrc("atelier", "O andamento e as notas são palpites: confira e corrija na partitura.")
                    dim: true
                }
            }

            // ------------------------------------------------------------------------------------ Pedir
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 1
                spacing: 8

                TextInputArea {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 80

                    hint: qsTrc("atelier", "Ex.: violinos tocam isto, compassos 9 a 16")
                    currentText: root.voiceCommand
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 20

                    onTextChanged: function(newTextValue) {
                        root.voiceCommand = newTextValue
                    }
                }

                CheckBox {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Usar o trecho selecionado como base")
                    checked: root.useSelectionAsBase
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 21
                    onClicked: root.useSelectionAsBase = !root.useSelectionAsBase
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Ouvir e pedir")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy && root.audioPath !== "" && root.voiceCommand.trim() !== ""
                    view: root
                    nav: 22
                    onClicked: root.runCommand()
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Ditar o pedido (em breve)")
                    enabled: false
                    view: root
                    nav: 23
                }

                Lbl {
                    text: root.status && root.status.ditado && root.status.ditado.mensagem ? root.status.ditado.mensagem : qsTrc("atelier", "Por enquanto, escreva o pedido. Dica: no Windows, a tecla Windows + H deixa você ditar em qualquer caixa de texto.")
                    dim: true
                    maximumLineCount: 5
                }
            }

            // ------------------------------------------------------------------------------------ Acordes
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 2
                spacing: 8

                SubTabs {
                    model: [qsTrc("atelier", "Do áudio"), qsTrc("atelier", "De uma foto"), qsTrc("atelier", "Do texto")]
                    currentIndex: root.chordSource
                    navigationPanel: root.navigationPanel
                    navigationRow: root.navigationRowStart + 30
                    onCurrentIndexChanged: root.chordSource = currentIndex
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.chordSource === 1
                    spacing: 8

                    Lbl {
                        text: qsTrc("atelier", "Tire uma foto da cifra ou da partitura e escolha o arquivo. Se a foto tiver notas de uma pauta, confira tudo à mão.")
                        dim: true
                        maximumLineCount: 5
                    }

                    Btn {
                        text: qsTrc("atelier", "Escolher a foto")
                        accentButton: root.photoPath === ""
                        view: root
                        nav: 31
                        onClicked: root.choosePhoto()
                    }

                    Lbl {
                        text: root.photoPath !== "" ? root.fileName(root.photoPath) : qsTrc("atelier", "Nenhuma foto escolhida.")
                        wrapMode: Text.WrapAnywhere
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Dica para ler a foto (opcional)")
                        view: root
                        nav: 32
                        value: root.hint
                        onValueChanged: root.hint = value
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.chordSource === 2
                    spacing: 8

                    Lbl {
                        text: qsTrc("atelier", "Escreva as cifras separadas por barras (um compasso entre cada uma), ou as notas como você fala.")
                        dim: true
                        maximumLineCount: 4
                    }

                    TextInputArea {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 80

                        hint: qsTrc("atelier", "Ex.: Cmaj7 | Am9 | Fm6 | G13sus4")
                        currentText: root.chordText
                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 33

                        onTextChanged: function(newTextValue) {
                            root.chordText = newTextValue
                        }
                    }

                    CheckBox {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Escrevi as notas como falo (dó, mi, sol)")
                        checked: root.spoken
                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 34
                        onClicked: root.spoken = !root.spoken
                    }
                }

                Stepper {
                    visible: root.chordSource !== 0
                    label: qsTrc("atelier", "Armadura (sustenidos; negativo = bemóis)")
                    value: root.keyFifths
                    from: -7
                    to: 7
                    view: root
                    nav: 35
                    onValueChanged: root.keyFifths = value
                }

                CheckBox {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Escrever as cifras na partitura")
                    checked: root.withSymbols
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 36
                    onClicked: root.withSymbols = !root.withSymbols
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Escrever os acordes")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                             && ((root.chordSource === 0 && root.audioPath !== "") || (root.chordSource === 1 && root.photoPath !== "") || (root.chordSource === 2 && root.chordText.trim() !== ""))
                    view: root
                    nav: 37
                    onClicked: root.runChords()
                }

                Lbl {
                    text: qsTrc("atelier", "Acordes novos entram no piano (mão direita em blocos, mão esquerda com o baixo). Acordes de jazz e modernos precisam de revisão.")
                    dim: true
                    maximumLineCount: 5
                }
            }

            // ------------------------------------------------------------------------------------ Mapa
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 3
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "O mapa mostra as seções da peça, a curva de intensidade e onde falta uma ligação entre elas.")
                    dim: true
                    maximumLineCount: 5
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Montar o mapa da peça")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 50
                    onClicked: root.runMap()
                }

                Lbl {
                    visible: root.pieceMap !== null
                    text: root.pieceMap ? root.pieceMap.summary + (root.pieceMap.comment ? "\n\n" + root.pieceMap.comment : "") : ""
                    maximumLineCount: 12
                }

                // A curva de intensidade, em barras
                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 60
                    visible: root.pieceMap !== null && root.pieceMap.curve.length > 0

                    Row {
                        anchors.fill: parent
                        spacing: 0

                        Repeater {
                            model: root.pieceMap ? root.pieceMap.curve : []

                            delegate: Rectangle {
                                id: bar

                                required property var modelData

                                width: root.pieceMap ? parent.width / Math.max(1, root.pieceMap.curve.length) : 0
                                height: parent.height * Math.max(0.04, bar.modelData.intensity)
                                anchors.bottom: parent.bottom
                                color: ui.theme.accentColor
                                opacity: 0.8
                            }
                        }
                    }
                }

                Repeater {
                    model: root.pieceMap ? root.pieceMap.sections : []

                    delegate: ColumnLayout {
                        id: mapSection

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        TextBox {
                            hint: qsTrc("atelier", "Nome da seção")
                            view: root
                            nav: 60 + mapSection.index
                            value: root.sectionNames[mapSection.modelData.id] !== undefined ? root.sectionNames[mapSection.modelData.id] : mapSection.modelData.name
                            onValueChanged: {
                                const names = root.sectionNames
                                names[mapSection.modelData.id] = value
                                root.sectionNames = names
                            }
                        }

                        Lbl {
                            text: qsTrc("atelier", "compassos %1 a %2 · intensidade média %3%").arg(mapSection.modelData.start_measure).arg(mapSection.modelData.end_measure)
                                  .arg(Math.round(mapSection.modelData.intensity_avg * 100))
                            dim: true
                        }
                    }
                }

                Btn {
                    visible: root.pieceMap !== null && root.pieceMap.sections.length > 0
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Guardar os nomes das seções")
                    view: root
                    nav: 90
                    onClicked: root.saveSectionNames()
                }

                Lbl {
                    visible: root.pieceMap !== null && root.pieceMap.gaps.length > 0
                    text: qsTrc("atelier", "Onde falta ligação")
                    bold: true
                }

                Repeater {
                    model: root.pieceMap ? root.pieceMap.gaps : []

                    delegate: ColumnLayout {
                        id: gap

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: qsTrc("atelier", "De %1 para %2 (%3)").arg(gap.modelData.from_name).arg(gap.modelData.to_name).arg(gap.modelData.severity)
                            bold: true
                        }

                        Lbl {
                            text: gap.modelData.reasons.join("\n") + (gap.modelData.suggestions.length > 0 ? "\n" + gap.modelData.suggestions.join("\n") : "")
                            maximumLineCount: 8
                        }

                        Btn {
                            text: qsTrc("atelier", "Ligar estas seções")
                            view: root
                            nav: 100 + gap.index
                            onClicked: root.linkSections(gap.modelData)
                        }
                    }
                }
            }
        }
    }
}
