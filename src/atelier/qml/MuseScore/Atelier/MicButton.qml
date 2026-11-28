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
// Parar nunca é barrado por outra ação em andamento; a faixa "Gravando o ditado" do painel também para (de qualquer aba).
FlatButton {
    id: root

    property var bridge: null
    property string key: "dictation"   // a chave da resposta (uma por campo: cada campo só recebe o próprio texto)
    property var view: null
    property int nav: 0

    readonly property var rec: root.bridge ? root.bridge.recorder : ({})
    readonly property bool dictationActive: root.rec.finalidade === "ditado"
                                            && (root.rec.estado === "gravando" || root.rec.estado === "contagem" || root.rec.estado === "limite")
    readonly property bool recordingAny: root.rec.estado === "gravando" || root.rec.estado === "contagem" || root.rec.estado === "limite"
    // Este campo é o dono do ditado em andamento (o texto vem para cá) até o texto chegar.
    readonly property bool recording: !!root.bridge && root.dictationActive && root.bridge.dictationOwner === root.key

    signal transcribed(string text)
    signal failed(string message)

    function timeoutMessage() {
        return qsTrc("atelier", "O ditado demorou demais para escrever. Tente uma fala mais curta, ou dite em partes.")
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

    // Toque: grava; toque de novo: para e escreve.
    function toggle() {
        if (root.recording || (root.dictationActive && root.bridge.dictationOwner === "")) {
            root.bridge.stopDictation()
            return
        }
        if (root.recordingAny) {
            root.failed(root.dictationActive ? qsTrc("atelier", "Já há um ditado gravando em outro campo. Pare aquele ditado antes (Parar o ditado).")
                                             : qsTrc("atelier", "O microfone está gravando em Gravar. Pare aquela gravação antes."))
            return
        }
        root.bridge.startRecording("ditado", { "owner": root.key })
    }

    visible: !!root.bridge && root.bridge.dictation.instalado === true
    enabled: !!root.bridge && root.bridge.connected && !root.bridge.dictationStopping && (root.recording || !root.bridge.workBusy)
    icon: root.recording ? IconCode.STOP : IconCode.MICROPHONE
    orientation: Qt.Horizontal
    accentButton: root.recording
    text: root.recording ? Math.floor(Number(root.rec.segundos) || 0) + " s" : ""
    minWidth: 0
    toolTipTitle: root.recording ? qsTrc("atelier", "Parar e escrever o que falei") : qsTrc("atelier", "Ditar")
    toolTipDescription: root.recording ? qsTrc("atelier", "Toque para parar; o texto entra no campo para você conferir.")
                                       : qsTrc("atelier", "Toque, fale o pedido (até 2 minutos) e toque de novo para parar. Nada é enviado sozinho.")
    accessible.name: root.toolTipTitle

    navigation.panel: root.view ? root.view.navigationPanel : null
    navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0

    onClicked: root.toggle()

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "recordStart" && !ok && data && data.kind === "ditado" && data.owner === root.key) {
                // "Escolher áudio" só ajuda quando o problema é o aparelho (sem microfone, sistema de áudio)
                root.failed(data.aparelho ? message + "\n" + qsTrc("atelier", "Sem microfone, use \"Escolher áudio\" (uma gravação do celular ou do Gravador de Voz).")
                                          : message)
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
