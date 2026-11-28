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

// Aba "Gravar" (Escrever): o compositor canta ou toca, ouve e, se gostar, envia para a partitura.
// - Antes de gravar: o que vai gravar (canto, guitarra...) e as indicações da PRÓXIMA gravação (compasso, andamento, balanço,
//   tom, texto livre; vazio = o que a partitura diz). Elas ficam guardadas com a gravação.
// - Cada gravação (tomada) tem o seu nome, o papel ("introdução", "melodia", "contracanto"...), a fonte e as indicações dela.
//   "Enviar para a partitura" usa as da gravação. Depois de enviar, "Corrigir esta gravação" muda as indicações DELA e
//   "Tentar de novo" troca a proposta (a correção fica guardada na gravação, e não passa para outra).
// - Nada é enviado sozinho e nenhuma proposta pendente é aceita ou jogada fora sem o compositor decidir.
// - As gravações do celular aparecem na mesma lista.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 6000

    property string notice: ""
    property string info: ""
    property var status: null           // GET /v1/voz2/status (há microfone?)

    // A próxima gravação
    property string source: "auto"
    property bool hintsOpen: false
    property string understood: ""      // o que vale para a próxima gravação (POST /v1/voz2/dicas)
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
    property var deleted: []
    property bool showDeleted: false
    property var roles: ["introdução", "melodia", "contracanto", "acompanhamento", "baixo", "ponte", "final", "ideia"]

    // O envio: a gravação que está indo (até a resposta) e a que está em vermelho na partitura (só com proposta de verdade)
    property string sendingTakeId: ""
    property string lastTakeId: ""      // a proposta pendente é desta gravação
    property string lastSummary: ""     // o "Entendi" dela (aparece uma vez só, embaixo, junto de Aceitar e Rejeitar)
    property string correctUnderstood: ""   // o que vale com a correção (POST /v1/voz2/dicas com a gravação)
    property string pendingPhoneSend: ""    // a ideia do celular que está virando tomada para ser enviada

    readonly property var rec: root.bridge ? root.bridge.recorder : ({})
    readonly property bool recordingAny: root.rec.estado === "gravando" || root.rec.estado === "contagem" || root.rec.estado === "limite"
    readonly property bool recording: root.recordingAny && root.rec.finalidade !== "ditado"
    readonly property var player: root.bridge ? root.bridge.player : ({})
    readonly property bool ready: !!root.bridge && root.bridge.connected && !root.bridge.workBusy
    readonly property alias nextHints: nextEditor          // só para o teste da tela
    readonly property alias correction: correctEditor

    readonly property var sources: ["auto", "canto", "guitarra", "outro"]

    // ---------------------------------------------------------------- nomes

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

    function joinParts(list) {
        return list.filter(function(x) { return !!x }).join(" · ")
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
        const k = nextEditor.keyName(d.key_fifths, d.key_mode)
        if (k !== "") {
            parts.push(k)
        }
        return parts.join(" · ")
    }

    function takeById(id) {
        for (let i = 0; i < root.takes.length; ++i) {
            if (root.takes[i].id === id) {
                return root.takes[i]
            }
        }
        return null
    }

    // ---------------------------------------------------------------- pedidos (o teste da tela chama as mesmas funções)

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts || {})
    }

    function refreshDefaults() {
        root.defaults = root.bridge ? root.bridge.scoreDefaults() : ({})
    }

    function refresh() {
        if (!root.bridge || root.bridge.workId === "") {
            root.takes = []
            root.phone = []
            root.deleted = []
            return
        }
        root.bridge.callTool("gravarLista", "GET", "/v1/voz2/takes?celular=true&apagados=true&obra=" + encodeURIComponent(root.bridge.workId), {}, {})
    }

    function checkHints() {
        root.refreshDefaults()
        root.bridge.callTool("gravarDicas", "POST", "/v1/voz2/dicas", { "hints": nextEditor.body(false), "defaults": root.defaults }, {})
    }

    function checkCorrection() {
        if (root.lastTakeId === "") {
            return
        }
        root.refreshDefaults()
        root.bridge.callTool("gravarDicasTomada", "POST", "/v1/voz2/dicas",
                             { "take_id": root.lastTakeId, "hints": correctEditor.body(true), "defaults": root.defaults }, {})
    }

    function record() {
        root.refreshDefaults()
        root.notice = ""
        root.info = ""
        root.bridge.startRecording("tomada", { "work_id": root.bridge.workId, "fonte": root.source, "dicas": nextEditor.body(false),
                                               "defaults": root.defaults, "metronomo": { "ligado": root.metronome, "contagem": root.countIn } })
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
        root.call("gravarImportar", "POST", "/v1/voz2/takes/importar", { "path": path, "work_id": root.bridge.workId, "fonte": root.source,
                                                                         "dicas": nextEditor.body(false) })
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

    function setSource(take, source) {
        root.call("gravarAlterar", "PATCH", "/v1/voz2/takes/" + take.id, { "fonte": source })
    }

    function remove(take) {
        if (root.isPlaying(take.id)) {
            root.bridge.stopAudio()
        }
        root.call("gravarApagar", "DELETE", "/v1/voz2/takes/" + take.id, {})
    }

    function restore(take) {
        root.call("gravarRestaurar", "POST", "/v1/voz2/takes/" + take.id + "/restaurar", {})
    }

    function archivePhone(idea) {
        root.call("gravarArquivar", "POST", "/v1/ideas/" + idea.id + "/archive", {})
    }

    // Há outra proposta em vermelho (do chat, de Compor ou de outra gravação)? Ela é trabalho pago ou do compositor: nunca é
    // aceita nem jogada fora sem ele decidir. Devolve true (e avisa) quando o envio tem de esperar.
    function blockedByProposal(takeId) {
        if (!root.bridge.hasProposal || (takeId !== "" && root.lastTakeId === takeId)) {
            return false
        }
        root.notice = qsTrc("atelier", "Há uma proposta esperando na partitura (em vermelho). Aceite ou rejeite antes de enviar esta gravação.")
        root.info = ""
        return true
    }

    // A ideia do celular vira tomada (cópia; a mesma ideia não vira duas) e, se pedido, é enviada logo depois.
    function bringPhone(idea, label, thenSend) {
        if (thenSend && root.blockedByProposal("")) {
            return
        }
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

    // "Enviar para a partitura": usa a fonte e as indicações GUARDADAS na gravação (o "auto" deixa o cérebro usar as dela).
    function send(takeId) {
        if (root.blockedByProposal(takeId)) {
            return
        }
        root.doSend(takeId, {})
    }

    // "Tentar de novo" com a correção: só para a gravação que está em vermelho; a proposta dela sai antes.
    function retry() {
        if (root.lastTakeId === "") {
            return
        }
        const takeId = root.lastTakeId
        if (root.bridge.hasProposal) {
            root.bridge.rejectProposal()   // é a desta gravação (blockedByProposal garante): o compositor pediu para refazer
        }
        root.doSend(takeId, correctEditor.body(true))
    }

    function doSend(takeId, hints) {
        root.refreshDefaults()
        root.sendingTakeId = takeId
        root.call("gravarEnviar", "POST", "/v1/voz2/takes/" + takeId + "/transcrever",
                  { "source": "auto", "hints": hints, "defaults": root.defaults, "target": root.targetBody(), "work_id": root.bridge.workId },
                  { "busy": true, "label": qsTrc("atelier", "Escrevendo a gravação na partitura"), "context": true, "apply": "proposal" })
    }

    function forgetSent() {
        root.lastTakeId = ""
        root.lastSummary = ""
        root.correctUnderstood = ""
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

    function sourceModel() {
        return [{ "text": qsTrc("atelier", "Fonte: automático"), "value": "auto" }, { "text": qsTrc("atelier", "Fonte: canto"), "value": "canto" },
                { "text": qsTrc("atelier", "Fonte: guitarra"), "value": "guitarra" }, { "text": qsTrc("atelier", "Fonte: outro"), "value": "outro" }]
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
                    const live = []
                    const gone = []
                    for (let i = 0; i < data.takes.length; ++i) {
                        (data.takes[i].apagado ? gone : live).push(data.takes[i])
                    }
                    root.takes = live
                    root.deleted = gone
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
                root.understood = ok ? (data.entendido.length > 0 ? qsTrc("atelier", "Vou usar: %1").arg(data.entendido.join("; "))
                                                                  : qsTrc("atelier", "Sem indicação: vale o que a partitura diz e o que eu ouvir."))
                                     : message
            } else if (key === "gravarDicasTomada") {
                root.correctUnderstood = ok ? qsTrc("atelier", "Com esta correção vou usar: %1").arg(data.entendido.join("; ")) : message
            } else if (key === "recordStart") {
                if (data && data.kind === "ditado") {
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
            } else if (key === "gravarAlterar" || key === "gravarApagar" || key === "gravarArquivar" || key === "gravarRestaurar") {
                root.notice = ok ? "" : message
                if (ok && key === "gravarApagar") {
                    root.info = qsTrc("atelier", "A gravação foi para a lixeira do Atelier. Para trazer de volta: Ver as apagadas > Restaurar.")
                }
                root.refresh()
            } else if (key === "gravarEnviar") {
                const sent = root.sendingTakeId
                root.sendingTakeId = ""
                root.notice = ok ? "" : message
                // Só uma proposta de verdade em vermelho faz desta gravação a "que está na partitura".
                if (ok && root.bridge.hasProposal && data && data.transcricao) {
                    root.lastTakeId = sent
                    root.lastSummary = data.transcricao.resumo
                    const t = data.take || root.takeById(sent)
                    correctEditor.load(t ? t.dicas : {})
                    root.checkCorrection()
                } else {
                    root.forgetSent()
                }
                root.refresh()
            } else if (key === "gravarEnviado") {
                root.refresh()
            }
        }

        function onProposalAccepted() {
            if (root.lastTakeId !== "") {
                root.bridge.callTool("gravarEnviado", "POST", "/v1/voz2/takes/" + root.lastTakeId + "/enviado", {}, {})
                root.forgetSent()
            }
        }

        function onHasProposalChanged() {
            if (!root.bridge.hasProposal && root.sendingTakeId === "") {
                root.forgetSent()   // rejeitada (ou desfeita): a gravação deixa de estar na partitura
            }
        }

        function onWorkIdChanged() {
            root.forgetSent()
            root.sendingTakeId = ""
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

            // ------------------------------------------------------------ corrigir a gravação que está em vermelho
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.lastTakeId !== ""
                spacing: 6

                Lbl {
                    text: qsTrc("atelier", "Corrigir esta gravação: %1").arg(root.takeById(root.lastTakeId) ? (root.takeById(root.lastTakeId).rotulo || qsTrc("atelier", "sem nome")) : "")
                    bold: true
                    maximumLineCount: 3
                }

                Lbl {
                    text: qsTrc("atelier", "O que eu entendi está embaixo, junto de Aceitar e Rejeitar. Errei algo? Mude aqui e toque em Tentar de novo (a correção fica guardada nesta gravação).")
                    dim: true
                    maximumLineCount: 6
                }

                HintsEditor {
                    id: correctEditor

                    view: root
                    nav: 30
                    defaults: root.defaults
                    onEdited: root.checkCorrection()
                }

                Lbl {
                    visible: root.correctUnderstood !== ""
                    text: root.correctUnderstood
                    dim: true
                    maximumLineCount: 12
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Tentar de novo")
                    accentButton: true
                    enabled: root.ready && !root.recordingAny
                    view: root
                    nav: 40
                    onClicked: root.retry()
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }
            }

            Lbl {
                text: qsTrc("atelier", "Cante ou toque. Ouça; se gostar, envie para a partitura.")
                dim: true
                maximumLineCount: 4
            }

            // ------------------------------------------------------------ a próxima gravação
            Lbl {
                text: qsTrc("atelier", "O que você vai gravar")
                bold: true
            }

            SubTabs {
                model: [qsTrc("atelier", "Automático"), qsTrc("atelier", "Canto"), qsTrc("atelier", "Guitarra"), qsTrc("atelier", "Outro")]
                currentIndex: root.sources.indexOf(root.source)
                navigationPanel: root.navigationPanel
                navigationRow: root.navigationRowStart + 1
                onCurrentIndexChanged: root.source = root.sources[currentIndex]
            }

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

                Lbl {
                    text: qsTrc("atelier", "Valem para a próxima gravação e ficam guardadas com ela.")
                    dim: true
                    maximumLineCount: 3
                }

                HintsEditor {
                    id: nextEditor

                    view: root
                    nav: 3
                    defaults: root.defaults
                    onEdited: root.checkHints()
                }

                Lbl {
                    visible: root.understood !== ""
                    text: root.understood
                    dim: true
                    maximumLineCount: 6
                }
            }

            CheckBox {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Metrônomo (clique no fone)")
                checked: root.metronome
                enabled: !root.recordingAny
                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 10
                onClicked: root.metronome = !root.metronome
            }

            Stepper {
                visible: root.metronome
                label: qsTrc("atelier", "Compassos de contagem")
                value: root.countIn
                from: 0
                to: 2
                view: root
                nav: 11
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
                    icon: IconCode.RECORD_FILL
                    text: qsTrc("atelier", "Gravar")
                    accentButton: true
                    enabled: !!root.bridge && root.bridge.connected && !root.recordingAny && root.bridge.workId !== ""
                    view: root
                    nav: 12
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
                    nav: 12
                    onClicked: root.stop()
                }

                Btn {
                    visible: root.recording
                    text: qsTrc("atelier", "Cancelar")
                    view: root
                    nav: 13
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

            // "O cérebro não responde" (a ponte parou de perguntar pela gravação) e outros avisos com a gravação parada
            NoticeStrip {
                text: !root.recordingAny && root.rec.estado === "parado" && !!root.rec.aviso ? root.rec.aviso : ""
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
                nav: 14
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
                    nav: 15
                    onClicked: root.useSelected = false
                }

                Btn {
                    text: qsTrc("atelier", "Na pauta selecionada")
                    accentButton: root.useSelected
                    view: root
                    nav: 16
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
                navigation.row: root.navigationRowStart + 17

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
                        text: root.joinParts([phoneRow.modelData.rotulo || phoneRow.modelData.titulo, phoneRow.modelData.papel, qsTrc("atelier", "do celular")])
                        bold: true
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                    }

                    Lbl {
                        text: root.joinParts([root.sourceName(phoneRow.modelData.fonte), root.shortDate(phoneRow.modelData.criado)])
                        dim: true
                        maximumLineCount: 2
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Nome (ex.: tema da ponte)")
                        view: root
                        nav: 200 + phoneRow.index * 10
                        value: phoneRow.modelData.rotulo || phoneRow.modelData.titulo
                        onTextEditingFinished: function(newTextValue) {
                            const name = String(newTextValue).trim()
                            if (name !== "" && name !== (phoneRow.modelData.rotulo || phoneRow.modelData.titulo)) {
                                root.bringPhone(phoneRow.modelData, name, false)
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
                            enabled: !root.recordingAny || root.isPlaying(phoneRow.modelData.id)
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

                    readonly property bool inScore: root.lastTakeId === takeRow.modelData.id

                    Layout.fillWidth: true
                    spacing: 4

                    SeparatorLine {
                        Layout.fillWidth: true
                    }

                    Lbl {
                        text: root.joinParts([takeRow.modelData.rotulo !== "" ? takeRow.modelData.rotulo : qsTrc("atelier", "Gravação sem nome"),
                                              takeRow.modelData.papel,
                                              takeRow.modelData.origem === "celular" ? qsTrc("atelier", "do celular") : "",
                                              takeRow.modelData.status === "enviado" ? qsTrc("atelier", "enviada") : "",
                                              takeRow.inScore ? qsTrc("atelier", "em vermelho na partitura") : ""])
                        bold: true
                        wrapMode: Text.Wrap
                        maximumLineCount: 3
                    }

                    Lbl {
                        text: root.joinParts([root.clock(takeRow.modelData.segundos), takeRow.modelData.metronomo ? qsTrc("atelier", "com metrônomo") : "",
                                              root.shortDate(takeRow.modelData.criado)])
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

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 4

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

                        StyledDropdown {
                            id: sourcePicker

                            Layout.fillWidth: true

                            model: root.sourceModel()
                            currentIndex: Math.max(0, root.sources.indexOf(takeRow.modelData.fonte))

                            navigation.panel: root.navigationPanel
                            navigation.row: root.navigationRowStart + 401 + takeRow.index * 10
                            navigation.column: 1

                            onActivated: function(index, value) {
                                sourcePicker.currentIndex = index
                                root.setSource(takeRow.modelData, value)
                            }
                        }
                    }

                    // O último "Entendi" desta gravação (a que está em vermelho mostra o dela embaixo, junto de Aceitar)
                    Lbl {
                        visible: !!takeRow.modelData.resumo && !takeRow.inScore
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
                            enabled: !root.recordingAny || root.isPlaying(takeRow.modelData.id)
                            view: root
                            nav: 402 + takeRow.index * 10
                            onClicked: root.play(takeRow.modelData.id, false)
                        }

                        Btn {
                            text: qsTrc("atelier", "Enviar para a partitura")
                            accentButton: true
                            enabled: root.ready && !root.recordingAny && !takeRow.inScore
                            view: root
                            nav: 403 + takeRow.index * 10
                            onClicked: root.send(takeRow.modelData.id)
                        }

                        Btn {
                            text: qsTrc("atelier", "Apagar")
                            toolTipTitle: qsTrc("atelier", "Vai para a lixeira do Atelier: Ver as apagadas > Restaurar traz de volta")
                            enabled: !takeRow.inScore
                            view: root
                            nav: 404 + takeRow.index * 10
                            onClicked: root.remove(takeRow.modelData)
                        }
                    }
                }
            }

            // ------------------------------------------------------------ as apagadas (a lixeira)
            Btn {
                visible: root.deleted.length > 0
                text: (root.showDeleted ? "▾ " : "▸ ") + qsTrc("atelier", "Ver as apagadas (%1)").arg(root.deleted.length)
                view: root
                nav: 900
                onClicked: root.showDeleted = !root.showDeleted
            }

            Repeater {
                model: root.showDeleted ? root.deleted : []

                delegate: RowLayout {
                    id: deletedRow

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 6

                    Lbl {
                        text: root.joinParts([deletedRow.modelData.rotulo || qsTrc("atelier", "Gravação sem nome"), root.shortDate(deletedRow.modelData.criado)])
                        dim: true
                        maximumLineCount: 2
                    }

                    Btn {
                        text: qsTrc("atelier", "Restaurar")
                        view: root
                        nav: 901 + deletedRow.index
                        onClicked: root.restore(deletedRow.modelData)
                    }
                }
            }
        }
    }
}
