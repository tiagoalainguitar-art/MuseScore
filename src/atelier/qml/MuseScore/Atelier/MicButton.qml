/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick

import Muse.Ui
import Muse.UiComponents

// Ditar num campo de pedido: toque para gravar, toque de novo para parar. O cérebro grava pelo microfone do computador,
// transcreve (Whisper, no próprio computador) e o texto entra no campo, para o compositor conferir antes de enviar. Só aparece
// com o ditado instalado. "Escolher áudio" (transcrever um arquivo) continua como reserva: transcribe(path) e chooseAndTranscribe().
FlatButton {
    id: root

    property var bridge: null
    property string key: "dictation"   // a chave da resposta (uma por campo: cada campo só recebe o próprio texto)
    property var view: null
    property int nav: 0

    property bool mine: false           // esta gravação de ditado foi começada por este botão
    readonly property var rec: root.bridge ? root.bridge.recorder : ({})
    readonly property bool recordingAny: root.rec.estado === "gravando" || root.rec.estado === "contagem"
    readonly property bool recording: root.mine && root.recordingAny && root.rec.finalidade === "ditado"

    signal transcribed(string text)
    signal failed(string message)

    // A espera cresce com a fala: o Whisper leva mais ou menos o tempo do áudio (mais um tanto para abrir o modelo).
    function timeoutFor(seconds) {
        return Math.round(60000 + 4000 * Math.max(0, seconds))
    }

    function timeoutMessage() {
        return qsTrc("atelier", "O ditado demorou demais para transcrever. Tente uma fala mais curta, ou dite em partes.")
    }

    // Transcreve um arquivo (o "Escolher áudio" e o teste da tela).
    function transcribe(path) {
        root.bridge.callTool(root.key, "POST", "/v1/dictation/transcribe", { "audio": { "path": path }, "vocabulario": root.bridge.workTitle() },
                             { "busy": true, "label": qsTrc("atelier", "Ouvindo a gravação"), "timeout": 600000, "timeoutMessage": root.timeoutMessage() })
    }

    function chooseAndTranscribe() {
        const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha a gravação do pedido"), [qsTrc("atelier", "Áudio (*.wav *.mp3 *.m4a *.flac *.ogg)")])
        if (path !== "") {
            root.transcribe(path)
        }
    }

    // Toque: grava; toque de novo: para e transcreve.
    function toggle() {
        if (root.recording) {
            const seconds = Number(root.rec.segundos) || 0
            root.mine = false
            root.bridge.callTool(root.key, "POST", "/v1/dictation/gravar/parar", { "vocabulario": root.bridge.workTitle() },
                                 { "busy": true, "label": qsTrc("atelier", "Ouvindo o que você falou"), "timeout": root.timeoutFor(seconds),
                                   "timeoutMessage": root.timeoutMessage() })
            return
        }
        if (root.recordingAny) {
            root.failed(qsTrc("atelier", "O microfone já está gravando (em Gravar ou em outro campo). Pare aquela gravação antes."))
            return
        }
        root.mine = true
        root.bridge.startRecording("ditado", {})
    }

    visible: !!root.bridge && root.bridge.dictation.instalado === true
    enabled: !!root.bridge && root.bridge.connected && (root.recording || !root.bridge.workBusy)
    icon: root.recording ? IconCode.STOP : IconCode.MICROPHONE
    orientation: Qt.Horizontal
    accentButton: root.recording
    text: root.recording ? Math.floor(Number(root.rec.segundos) || 0) + " s" : ""
    minWidth: 0
    toolTipTitle: root.recording ? qsTrc("atelier", "Parar e escrever o que falei") : qsTrc("atelier", "Ditar")
    toolTipDescription: root.recording ? qsTrc("atelier", "Toque para parar; o texto entra no campo para você conferir.")
                                       : qsTrc("atelier", "Toque, fale o pedido e toque de novo para parar. Nada é enviado sozinho.")
    accessible.name: root.toolTipTitle

    navigation.panel: root.view ? root.view.navigationPanel : null
    navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0

    onClicked: root.toggle()

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "recordStart" && root.mine && data === "ditado" && !ok) {
                root.mine = false
                root.failed(message + "\n" + qsTrc("atelier", "Sem microfone, use \"Escolher áudio\" (uma gravação do celular ou do Gravador de Voz)."))
                return
            }
            if (key !== root.key) {
                return
            }
            if (!ok) {
                root.failed(message)
            } else if (data.aviso) {
                root.failed(data.aviso)
            } else {
                root.transcribed(String(data.text).trim())
            }
        }
    }
}
