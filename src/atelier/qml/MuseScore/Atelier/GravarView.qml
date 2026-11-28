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

// Aba "Gravar" (Escrever): o compositor canta ou toca, ouve e, se gostar, envia para a partitura. Antes de gravar ele pode
// dizer o que é (canto, guitarra...) e dar indicações (compasso, andamento, balanço, tom, texto livre); sem indicação vale o
// que a partitura diz no ponto de inserção. Cada gravação vira uma tomada da obra, com nome e papel ("introdução",
// "melodia", "contracanto"...). As gravações do celular aparecem na mesma lista. Nada é enviado sozinho: "Enviar para a
// partitura" volta como proposta em vermelho (Aceitar ou Rejeitar), com o "Entendi: ..." do cérebro e um jeito rápido de
// corrigir e tentar de novo.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 6000

    property string notice: ""
    property string info: ""
    property var status: null           // GET /v1/voz2/status (há microfone?)

    // O que vai ser gravado e as indicações (todas opcionais; vazio = o que a partitura diz)
    property string source: "auto"
    property bool hintsOpen: false
    property string hMeter: ""
    property string hTempo: ""          // "", "lento", "médio", "rápido" ou "numero"
    property string hTempoNumber: ""
    property string hFeel: ""
    property string hKey: ""
    property string hText: ""
    property string understood: ""      // o que o cérebro entendeu das indicações (POST /v1/voz2/dicas)
    property bool metronome: false
    property int countIn: 1
    property var defaults: ({})         // o que a partitura diz no ponto de inserção

    // Para onde vai
    property bool useSelected: false
    property string newInstrument: ""   // vazio: o Atelier escolhe (guitarra para violão, violino para canto)
    readonly property string selText: root.bridge ? root.bridge.selectionInfo : ""

    // A lista
    property var takes: []
    property var phone: []
    property var roles: ["introdução", "melodia", "contracanto", "acompanhamento", "baixo", "ponte", "final", "ideia"]

    // O último envio (para o "Entendi", o "Tentar de novo" e o "enviado" depois de Aceitar)
    property string lastTakeId: ""
    property string lastSummary: ""
    property string pendingPhoneSend: ""   // a ideia do celular que está virando tomada para ser enviada

    readonly property var rec: root.bridge ? root.bridge.recorder : ({})
    readonly property bool recordingAny: root.rec.estado === "gravando" || root.rec.estado === "contagem"
    readonly property bool recording: root.recordingAny && root.rec.finalidade !== "ditado"
    readonly property var player: root.bridge ? root.bridge.player : ({})
    readonly property bool ready: !!root.bridge && root.bridge.connected && !root.bridge.workBusy

    readonly property var meters: ["4/4", "3/4", "2/4", "6/8", "9/8", "12/8", "5/4", "2/2"]

    // ---------------------------------------------------------------- nomes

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

    function sourceName(s) {
        return { "auto": qsTrc("atelier", "automático"), "canto": qsTrc("atelier", "canto"), "assobio": qsTrc("atelier", "assobio"),
                 "guitarra": qsTrc("atelier", "guitarra"), "outro": qsTrc("atelier", "outro") }[s] || ""
    }

    function clock(seconds) {
        const s = Math.max(0, Math.floor(Number(seconds) || 0))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }

    function shortDate(iso) {
        const d = new Date(iso)
        return isNaN(d.getTime()) ? "" : d.toLocaleString(Qt.locale("pt_BR"), "dd/MM HH:mm")
    }

    // ---------------------------------------------------------------- pedidos (o teste da tela chama as mesmas funções)

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts || {})
    }

    // Só as indicações que o compositor deu (o resto vem da tomada, da partitura ou do que o cérebro achar).
    function hints() {
        const h = {}
        if (root.hMeter !== "") {
            h.time_signature = root.hMeter
        }
        if (root.hTempo === "numero") {
            const n = parseFloat(root.hTempoNumber.replace(",", "."))
            if (!isNaN(n) && n > 0) {
                h.bpm = n
            }
        } else if (root.hTempo !== "") {
            h.tempo = root.hTempo
        }
        if (root.hFeel !== "") {
            h.feel = root.hFeel
        }
        if (root.hKey.trim() !== "") {
            h.key = root.hKey.trim()
        }
        if (root.hText.trim() !== "") {
            h.text = root.hText.trim()
        }
        return h
    }

    function refreshDefaults() {
        root.defaults = root.bridge ? root.bridge.scoreDefaults() : ({})
    }

    function refresh() {
        if (!root.bridge || root.bridge.workId === "") {
            root.takes = []
            root.phone = []
            return
        }
        root.bridge.callTool("gravarLista", "GET", "/v1/voz2/takes?celular=true&obra=" + encodeURIComponent(root.bridge.workId), {}, {})
    }

    function checkHints() {
        root.refreshDefaults()
        root.bridge.callTool("gravarDicas", "POST", "/v1/voz2/dicas", { "hints": root.hints(), "defaults": root.defaults }, {})
    }

    function record() {
        root.refreshDefaults()
        root.notice = ""
        root.info = ""
        root.bridge.startRecording("tomada", { "work_id": root.bridge.workId, "fonte": root.source, "dicas": root.hints(), "defaults": root.defaults,
                                               "metronomo": { "ligado": root.metronome, "contagem": root.countIn } })
    }

    function stop() {
        root.bridge.stopRecording()
    }

    function cancel() {
        root.bridge.cancelRecording()
    }

    function chooseFile() {
        const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha a gravação"), [qsTrc("atelier", "Áudio (*.wav *.mp3 *.flac *.ogg *.m4a *.aac *.webm *.opus)")])
        if (path !== "") {
            root.importFile(path)
        }
    }

    function importFile(path) {
        root.call("gravarImportar", "POST", "/v1/voz2/takes/importar", { "path": path, "work_id": root.bridge.workId, "fonte": root.source, "dicas": root.hints() })
    }

    function isPlaying(id) {
        return root.player.tocando === true && root.player.id === id
    }

    function play(id, isPhone) {
        if (root.isPlaying(id)) {
            root.bridge.stopAudio()
            return
        }
        root.notice = ""
        root.bridge.playAudio(isPhone ? { "idea_id": id } : { "take_id": id })
    }

    function rename(take, text) {
        if (text.trim() === take.rotulo) {
            return
        }
        root.call("gravarAlterar", "PATCH", "/v1/voz2/takes/" + take.id, { "rotulo": text.trim() })
    }

    function setRole(take, role) {
        root.call("gravarAlterar", "PATCH", "/v1/voz2/takes/" + take.id, { "papel": role })
    }

    function remove(take) {
        if (root.isPlaying(take.id)) {
            root.bridge.stopAudio()
        }
        root.call("gravarApagar", "DELETE", "/v1/voz2/takes/" + take.id, {})
    }

    function archivePhone(idea) {
        root.call("gravarArquivar", "POST", "/v1/ideas/" + idea.id + "/archive", {})
    }

    // A ideia do celular vira tomada (cópia; a mesma ideia não vira duas) e, se pedido, é enviada logo depois.
    function bringPhone(idea, label, thenSend) {
        root.pendingPhoneSend = thenSend ? idea.id : ""
        const body = { "idea_id": idea.id, "work_id": root.bridge.workId }
        if (label !== undefined && label.trim() !== "") {
            body.rotulo = label.trim()
        }
        root.call("gravarImportar", "POST", "/v1/voz2/takes/importar", body)
    }

    function targetBody() {
        const target = {}
        const part = root.useSelected ? root.bridge.targetPart() : ({})
        if (part.token) {
            target.part = part.token
            if (part.instrument) {
                target.instrument = part.instrument
            }
            target.part_staves = part.staves
            target.start_measure = part.startMeasure
            target.start_index = part.startIndex
        } else {
            if (root.newInstrument !== "") {
                target.instrument = root.newInstrument
            }
            const range = root.bridge.targetPart()
            if (range.token) {
                target.start_measure = range.startMeasure
                target.start_index = range.startIndex
            }
        }
        return target
    }

    // "Enviar para a partitura". De novo com a mesma tomada ("Tentar de novo"): a proposta anterior sai antes.
    function send(takeId) {
        if (root.bridge.hasProposal && root.lastTakeId === takeId) {
            root.bridge.rejectProposal()
        }
        root.refreshDefaults()
        root.lastSummary = ""
        root.lastTakeId = takeId
        root.call("gravarEnviar", "POST", "/v1/voz2/takes/" + takeId + "/transcrever",
                  { "source": root.source, "hints": root.hints(), "defaults": root.defaults, "target": root.targetBody(), "work_id": root.bridge.workId },
                  { "busy": true, "label": qsTrc("atelier", "Escrevendo a gravação na partitura"), "context": true, "apply": "proposal" })
    }

    function retry() {
        if (root.lastTakeId !== "") {
            root.send(root.lastTakeId)
        }
    }

    function instrumentModel() {
        const list = [{ "text": qsTrc("atelier", "Instrumento: automático"), "value": "" }]
        const all = root.bridge ? root.bridge.instruments : []
        for (let i = 0; i < all.length; ++i) {
            list.push({ "text": all[i].name, "value": all[i].id })
        }
        return list
    }

    function roleModel() {
        const list = [{ "text": qsTrc("atelier", "O que é (papel)"), "value": "" }]
        for (let i = 0; i < root.roles.length; ++i) {
            list.push({ "text": root.roles[i], "value": root.roles[i] })
        }
        return list
    }

    function defaultsText() {
        const d = root.defaults
        const parts = []
        if (d.time_signature) {
            parts.push(d.time_signature)
        }
        if (d.bpm) {
            parts.push(qsTrc("atelier", "semínima = %1").arg(Math.round(d.bpm)))
        }
        const k = root.keyName(d.key_fifths, d.key_mode)
        if (k !== "") {
            parts.push(k)
        }
        return parts.join(" · ")
    }

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.refreshDefaults()
            root.refresh()
            root.bridge.refreshRecorder()
            root.bridge.callTool("gravarStatus", "GET", "/v1/voz2/status", {}, {})
        }
    }

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "gravarLista") {
                if (ok) {
                    root.takes = data.takes
                    root.phone = data.celular || []
                    if (data.papeis && data.papeis.length > 0) {
                        root.roles = data.papeis
                    }
                }
            } else if (key === "gravarStatus") {
                if (ok) {
                    root.status = data
                }
            } else if (key === "gravarDicas") {
                root.understood = ok ? (data.entendido.length > 0 ? qsTrc("atelier", "Entendi: %1").arg(data.entendido.join("; "))
                                                                  : qsTrc("atelier", "Sem indicação: vale o que a partitura diz e o que eu ouvir."))
                                     : message
            } else if (key === "recordStart") {
                if (data === "ditado" || (data && data.kind === "ditado")) {
                    return
                }
                root.notice = ok ? "" : message
                if (ok && data.recuperadas > 0) {
                    root.info = qsTrc("atelier", "Uma gravação que tinha ficado pela metade voltou para a lista, como “(recuperada)”.")
                    root.refresh()
                }
            } else if (key === "recordStop") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.info = qsTrc("atelier", "Gravação guardada. Ouça; se gostar, toque em Enviar para a partitura.")
                    root.refresh()
                }
            } else if (key === "recordCancel") {
                root.notice = ok ? "" : message
            } else if (key === "play") {
                if (!ok) {
                    root.notice = message
                }
            } else if (key === "gravarImportar") {
                root.notice = ok ? "" : message
                const sendNow = ok && root.pendingPhoneSend !== ""
                root.pendingPhoneSend = ""
                root.refresh()
                if (sendNow) {
                    root.send(data.id)
                }
            } else if (key === "gravarAlterar" || key === "gravarApagar" || key === "gravarArquivar") {
                root.notice = ok ? "" : message
                if (ok && key === "gravarApagar") {
                    root.info = qsTrc("atelier", "A gravação foi para a lixeira do Atelier.")
                }
                root.refresh()
            } else if (key === "gravarEnviar") {
                root.notice = ok ? "" : message
                root.lastSummary = ok && data && data.transcricao ? data.transcricao.resumo : ""
                if (ok) {
                    root.refresh()
                }
            } else if (key === "gravarEnviado") {
                root.refresh()
            }
        }

        function onProposalAccepted() {
            if (root.lastTakeId !== "") {
                root.bridge.callTool("gravarEnviado", "POST", "/v1/voz2/takes/" + root.lastTakeId + "/enviado", {}, {})
                root.lastTakeId = ""
                root.lastSummary = ""
            }
        }

        function onWorkIdChanged() {
            if (root.visible) {
                root.refresh()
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

            NoticeStrip {
                text: root.notice
            }

            Lbl {
                visible: root.info !== ""
                text: root.info
                bold: true
                maximumLineCount: 6
            }

            Lbl {
                text: qsTrc("atelier", "Cante ou toque. Ouça; se gostar, envie para a partitura.")
                dim: true
                maximumLineCount: 4
            }

            // ------------------------------------------------------------ o que vai gravar
            Lbl {
                text: qsTrc("atelier", "O que você vai gravar")
                bold: true
            }

            SubTabs {
                model: [qsTrc("atelier", "Automático"), qsTrc("atelier", "Canto"), qsTrc("atelier", "Guitarra"), qsTrc("atelier", "Outro")]
                currentIndex: ["auto", "canto", "guitarra", "outro"].indexOf(root.source)
                navigationPanel: root.navigationPanel
                navigationRow: root.navigationRowStart + 1
                onCurrentIndexChanged: root.source = ["auto", "canto", "guitarra", "outro"][currentIndex]
            }

            // ------------------------------------------------------------ indicações
            Btn {
                text: (root.hintsOpen ? "▾ " : "▸ ") + qsTrc("atelier", "Indicações (se quiser)")
                view: root
                nav: 2
                onClicked: root.hintsOpen = !root.hintsOpen
            }

            ColumnLayout {
                Layout.fillWidth: true
                visible: root.hintsOpen
                spacing: 6

                Lbl {
                    text: root.defaultsText() !== "" ? qsTrc("atelier", "A partitura diz: %1").arg(root.defaultsText()) : ""
                    visible: text !== ""
                    dim: true
                    maximumLineCount: 3
                }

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
                    currentIndex: root.hMeter === "" ? 0 : root.meters.indexOf(root.hMeter) + 1

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 3

                    onActivated: function(index, value) {
                        meterPicker.currentIndex = index
                        root.hMeter = value
                        root.checkHints()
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
                    currentIndex: ["", "lento", "médio", "rápido", "numero"].indexOf(root.hTempo)

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 4

                    onActivated: function(index, value) {
                        tempoPicker.currentIndex = index
                        root.hTempo = value
                        root.checkHints()
                    }
                }

                TextBox {
                    visible: root.hTempo === "numero"
                    hint: qsTrc("atelier", "Batidas por minuto, ex.: 72")
                    view: root
                    nav: 5
                    value: root.hTempoNumber
                    onValueChanged: root.hTempoNumber = value
                    onTextEditingFinished: root.checkHints()
                }

                StyledDropdown {
                    id: feelPicker

                    Layout.fillWidth: true

                    model: [{ "text": qsTrc("atelier", "Balanço: não sei"), "value": "" }, { "text": qsTrc("atelier", "Reto"), "value": "reto" },
                            { "text": qsTrc("atelier", "Swing"), "value": "swing" }, { "text": qsTrc("atelier", "Shuffle"), "value": "shuffle" },
                            { "text": qsTrc("atelier", "Latino"), "value": "latino" }]
                    currentIndex: ["", "reto", "swing", "shuffle", "latino"].indexOf(root.hFeel)

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 6

                    onActivated: function(index, value) {
                        feelPicker.currentIndex = index
                        root.hFeel = value
                        root.checkHints()
                    }
                }

                TextBox {
                    hint: root.keyName(root.defaults.key_fifths, root.defaults.key_mode) !== ""
                          ? qsTrc("atelier", "Tom (vazio: %1)").arg(root.keyName(root.defaults.key_fifths, root.defaults.key_mode))
                          : qsTrc("atelier", "Tom, ex.: Ré menor")
                    view: root
                    nav: 7
                    value: root.hKey
                    onValueChanged: root.hKey = value
                    onTextEditingFinished: root.checkHints()
                }

                TextBox {
                    hint: qsTrc("atelier", "Em palavras, ex.: 12/8, blues lento")
                    view: root
                    nav: 8
                    value: root.hText
                    onValueChanged: root.hText = value
                    onTextEditingFinished: root.checkHints()
                }

                Lbl {
                    visible: root.understood !== ""
                    text: root.understood
                    dim: true
                    maximumLineCount: 6
                }
            }

            // ------------------------------------------------------------ metrônomo
            CheckBox {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Metrônomo (clique no fone)")
                checked: root.metronome
                enabled: !root.recordingAny
                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 9
                onClicked: root.metronome = !root.metronome
            }

            Stepper {
                visible: root.metronome
                label: qsTrc("atelier", "Compassos de contagem")
                value: root.countIn
                from: 0
                to: 2
                view: root
                nav: 10
                onValueChanged: root.countIn = value
            }

            // ------------------------------------------------------------ gravar / parar
            RowLayout {
                Layout.fillWidth: true
                spacing: 6

                Btn {
                    Layout.fillWidth: true

                    visible: !root.recording
                    orientation: Qt.Horizontal
                    icon: IconCode.MICROPHONE
                    text: qsTrc("atelier", "Gravar")
                    accentButton: true
                    enabled: !!root.bridge && root.bridge.connected && !root.recordingAny && root.bridge.workId !== ""
                    view: root
                    nav: 11
                    onClicked: root.record()
                }

                Btn {
                    Layout.fillWidth: true

                    visible: root.recording
                    orientation: Qt.Horizontal
                    icon: IconCode.STOP
                    text: qsTrc("atelier", "Parar")
                    accentButton: true
                    view: root
                    nav: 11
                    onClicked: root.stop()
                }

                Btn {
                    visible: root.recording
                    text: qsTrc("atelier", "Cancelar")
                    view: root
                    nav: 12
                    onClicked: root.cancel()
                }
            }

            // Medidor de volume e o tempo
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.recording
                spacing: 2

                Lbl {
                    text: root.rec.estado === "contagem" ? qsTrc("atelier", "Contagem… faltam %1 tempos").arg(root.rec.contagem_restante)
                                                         : qsTrc("atelier", "Gravando… %1").arg(root.clock(root.rec.segundos))
                    bold: true
                }

                Rectangle {
                    id: meter

                    Layout.fillWidth: true
                    Layout.preferredHeight: 8
                    radius: 4
                    color: ui.theme.buttonColor

                    Rectangle {
                        width: parent.width * Math.max(0, Math.min(1, Number(root.rec.nivel) || 0))
                        height: parent.height
                        radius: 4
                        color: root.rec.saturou ? "#C0392B" : ui.theme.accentColor
                    }
                }

                Lbl {
                    visible: !!root.rec.aviso
                    text: root.rec.aviso || ""
                    maximumLineCount: 3
                }
            }

            Lbl {
                visible: !!root.status && !!root.status.gravacao && root.status.gravacao.disponivel === false
                text: root.status && root.status.gravacao ? (root.status.gravacao.mensagem || "") : ""
                dim: true
                maximumLineCount: 6
            }

            Lbl {
                visible: !!root.bridge && root.bridge.workId === ""
                text: qsTrc("atelier", "Abra uma partitura para gravar: as gravações ficam guardadas com a obra.")
                dim: true
                maximumLineCount: 3
            }

            Btn {
                text: qsTrc("atelier", "Escolher um arquivo de áudio")
                enabled: !!root.bridge && root.bridge.connected && !root.recordingAny && root.bridge.workId !== ""
                view: root
                nav: 13
                onClicked: root.chooseFile()
            }

            // ------------------------------------------------------------ para onde vai
            SeparatorLine {
                Layout.fillWidth: true
            }

            Lbl {
                text: qsTrc("atelier", "Para onde vai")
                bold: true
            }

            Flow {
                Layout.fillWidth: true
                spacing: 6

                Btn {
                    text: qsTrc("atelier", "Numa pauta nova")
                    accentButton: !root.useSelected
                    view: root
                    nav: 14
                    onClicked: root.useSelected = false
                }

                Btn {
                    text: qsTrc("atelier", "Na pauta selecionada")
                    accentButton: root.useSelected
                    view: root
                    nav: 15
                    onClicked: root.useSelected = true
                }
            }

            StyledDropdown {
                id: instrumentPicker

                Layout.fillWidth: true
                visible: !root.useSelected

                model: root.instrumentModel()
                currentIndex: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 16

                onActivated: function(index, value) {
                    instrumentPicker.currentIndex = index
                    root.newInstrument = value
                }
            }

            Lbl {
                text: root.selText !== "" ? qsTrc("atelier", "Começa em: %1").arg(root.selText)
                                          : qsTrc("atelier", "Começa no compasso 1. Para começar em outro lugar, selecione ali.")
                dim: true
                maximumLineCount: 4
            }

            // ------------------------------------------------------------ o que entendi (depois de enviar)
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.lastSummary !== ""
                spacing: 6

                Lbl {
                    text: root.lastSummary
                    bold: true
                    maximumLineCount: 10
                }

                Lbl {
                    text: qsTrc("atelier", "Errei algo? Abra as Indicações, corrija (compasso, andamento...) e toque em Tentar de novo.")
                    dim: true
                    maximumLineCount: 4
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Tentar de novo")
                    enabled: root.ready && !root.recordingAny
                    view: root
                    nav: 17
                    onClicked: {
                        root.hintsOpen = true
                        root.retry()
                    }
                }
            }

            // ------------------------------------------------------------ as gravações
            SeparatorLine {
                Layout.fillWidth: true
            }

            Lbl {
                text: qsTrc("atelier", "Gravações desta obra")
                bold: true
            }

            Lbl {
                visible: root.takes.length === 0 && root.phone.length === 0
                text: qsTrc("atelier", "Ainda não há gravações. Toque em Gravar (ou grave no celular).")
                dim: true
                maximumLineCount: 3
            }

            // As do celular que ainda não viraram tomada
            Repeater {
                model: root.phone

                delegate: ColumnLayout {
                    id: phoneRow

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 4

                    SeparatorLine {
                        Layout.fillWidth: true
                    }

                    Lbl {
                        text: (phoneRow.modelData.rotulo || phoneRow.modelData.titulo) + "  ·  " + qsTrc("atelier", "do celular")
                        bold: true
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 3
                    }

                    Lbl {
                        text: [phoneRow.modelData.papel, root.sourceName(phoneRow.modelData.fonte), root.shortDate(phoneRow.modelData.criado)]
                              .filter(function(x) { return x !== "" }).join(" · ")
                        dim: true
                        maximumLineCount: 2
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Nome (ex.: introdução)")
                        view: root
                        nav: 200 + phoneRow.index * 10
                        value: phoneRow.modelData.rotulo
                        onTextEditingFinished: function(newTextValue) {
                            if (String(newTextValue).trim() !== "" && String(newTextValue).trim() !== phoneRow.modelData.rotulo) {
                                root.bringPhone(phoneRow.modelData, String(newTextValue), false)
                            }
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Btn {
                            orientation: Qt.Horizontal
                            icon: root.isPlaying(phoneRow.modelData.id) ? IconCode.STOP : IconCode.PLAY
                            text: root.isPlaying(phoneRow.modelData.id) ? qsTrc("atelier", "Parar") : qsTrc("atelier", "Ouvir")
                            view: root
                            nav: 201 + phoneRow.index * 10
                            onClicked: root.play(phoneRow.modelData.id, true)
                        }

                        Btn {
                            text: qsTrc("atelier", "Enviar para a partitura")
                            accentButton: true
                            enabled: root.ready && !root.recordingAny
                            view: root
                            nav: 202 + phoneRow.index * 10
                            onClicked: root.bringPhone(phoneRow.modelData, "", true)
                        }

                        Btn {
                            text: qsTrc("atelier", "Arquivar")
                            toolTipTitle: qsTrc("atelier", "Some da lista; o arquivo continua na pasta de ideias")
                            view: root
                            nav: 203 + phoneRow.index * 10
                            onClicked: root.archivePhone(phoneRow.modelData)
                        }
                    }
                }
            }

            // As tomadas da obra (gravadas aqui, trazidas do celular ou de um arquivo)
            Repeater {
                model: root.takes

                delegate: ColumnLayout {
                    id: takeRow

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 4

                    SeparatorLine {
                        Layout.fillWidth: true
                    }

                    Lbl {
                        text: (takeRow.modelData.rotulo !== "" ? takeRow.modelData.rotulo : qsTrc("atelier", "Gravação sem nome"))
                              + (takeRow.modelData.origem === "celular" ? "  ·  " + qsTrc("atelier", "do celular") : "")
                              + (takeRow.modelData.status === "enviado" ? "  ·  " + qsTrc("atelier", "enviada") : "")
                        bold: true
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: 3
                    }

                    Lbl {
                        text: [root.clock(takeRow.modelData.segundos), root.sourceName(takeRow.modelData.fonte), takeRow.modelData.metronomo ? qsTrc("atelier", "com metrônomo") : "",
                               root.shortDate(takeRow.modelData.criado)].filter(function(x) { return x !== "" }).join(" · ")
                        dim: true
                        maximumLineCount: 2
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Nome (ex.: introdução)")
                        view: root
                        nav: 400 + takeRow.index * 10
                        value: takeRow.modelData.rotulo
                        onTextEditingFinished: function(newTextValue) {
                            root.rename(takeRow.modelData, String(newTextValue))
                        }
                    }

                    StyledDropdown {
                        id: rolePicker

                        Layout.fillWidth: true

                        model: root.roleModel()
                        currentIndex: Math.max(0, root.roles.indexOf(takeRow.modelData.papel) + 1)

                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 401 + takeRow.index * 10

                        onActivated: function(index, value) {
                            rolePicker.currentIndex = index
                            root.setRole(takeRow.modelData, value)
                        }
                    }

                    Lbl {
                        visible: !!takeRow.modelData.resumo
                        text: takeRow.modelData.resumo || ""
                        dim: true
                        maximumLineCount: 4
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Btn {
                            orientation: Qt.Horizontal
                            icon: root.isPlaying(takeRow.modelData.id) ? IconCode.STOP : IconCode.PLAY
                            text: root.isPlaying(takeRow.modelData.id) ? qsTrc("atelier", "Parar") : qsTrc("atelier", "Ouvir")
                            view: root
                            nav: 402 + takeRow.index * 10
                            onClicked: root.play(takeRow.modelData.id, false)
                        }

                        Btn {
                            text: qsTrc("atelier", "Enviar para a partitura")
                            accentButton: true
                            enabled: root.ready && !root.recordingAny
                            view: root
                            nav: 403 + takeRow.index * 10
                            onClicked: root.send(takeRow.modelData.id)
                        }

                        Btn {
                            text: qsTrc("atelier", "Apagar")
                            toolTipTitle: qsTrc("atelier", "Vai para a lixeira do Atelier (dá para voltar)")
                            view: root
                            nav: 404 + takeRow.index * 10
                            onClicked: root.remove(takeRow.modelData)
                        }
                    }
                }
            }
        }
    }
}
