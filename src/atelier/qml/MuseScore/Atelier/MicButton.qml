/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick

import Muse.Ui
import Muse.UiComponents

// Ditar num campo de pedido: o compositor escolhe uma gravação (do celular ou do Gravador de Voz do Windows), o cérebro
// transcreve (Whisper, no próprio computador) e o texto entra no campo, para ele conferir antes de enviar. Só aparece com o
// ditado instalado. Gravar direto pelo microfone vem depois (o MuseScore compilado aqui não grava som).
FlatButton {
    id: root

    property var bridge: null
    property string key: "dictation"   // a chave da resposta (uma por campo: cada campo só recebe o próprio texto)
    property var view: null
    property int nav: 0

    signal transcribed(string text)
    signal failed(string message)

    // Só para o teste da tela: transcreve um arquivo sem abrir o seletor.
    function transcribe(path) {
        root.bridge.callTool(root.key, "POST", "/v1/dictation/transcribe", { "audio": { "path": path }, "vocabulario": root.bridge.workTitle() },
                             { "busy": true, "label": qsTrc("atelier", "Ouvindo a gravação") })
    }

    visible: !!root.bridge && root.bridge.dictation.instalado === true
    enabled: !!root.bridge && root.bridge.connected && !root.bridge.workBusy
    icon: IconCode.MICROPHONE
    minWidth: 0
    toolTipTitle: qsTrc("atelier", "Ditar de uma gravação")
    toolTipDescription: qsTrc("atelier", "Escolha o arquivo de áudio; o texto entra no campo para você conferir.")
    accessible.name: root.toolTipTitle

    navigation.panel: root.view ? root.view.navigationPanel : null
    navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0

    onClicked: {
        const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha a gravação do pedido"), [qsTrc("atelier", "Áudio (*.wav *.mp3 *.m4a *.flac *.ogg)")])
        if (path !== "") {
            root.transcribe(path)
        }
    }

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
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
