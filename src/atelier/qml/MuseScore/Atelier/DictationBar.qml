/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// O ditado na Conversa: com o modelo instalado, o botão do microfone (toque, fale, toque de novo), "Escolher áudio" (uma
// gravação já feita) e o idioma; sem ele, o botão "Baixar o ditado" (com confirmação, andamento e Cancelar). O texto
// reconhecido vai para a caixa de pedido, sem enviar.
ColumnLayout {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 0

    property bool confirming: false   // "Baixar cerca de 490 MB agora?"
    property string status: ""        // o último aviso do ditado ("Não ouvi fala...", erro do download)

    readonly property var state: root.bridge ? root.bridge.dictation : ({})
    readonly property bool installed: root.state.instalado === true
    readonly property bool downloading: root.state.baixando === true
    readonly property int sizeMb: root.state.tamanho_mb ? root.state.tamanho_mb : 500

    signal transcribed(string text)

    // Só para o teste da tela: ditar um arquivo sem o seletor, gravar e parar pelo microfone, e as escolhas dos botões.
    function dictateFile(path) {
        root.status = ""
        mic.transcribe(path)
    }

    function toggleMic() {
        root.status = ""
        mic.toggle()
    }

    readonly property bool micRecording: mic.recording

    function startDownload() {
        root.confirming = false
        root.status = ""
        root.bridge.downloadDictation()
    }

    function languageIndex() {
        const lang = root.state.idioma
        return lang === "en" ? 1 : (lang === "auto" ? 2 : 0)
    }

    Layout.fillWidth: true
    spacing: 4

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "dictationDownload" || key === "dictationLanguage") {
                root.status = ok ? (key === "dictationDownload" ? message : "") : message
            }
        }
    }

    // Instalado: microfone, escolher um áudio e o idioma
    RowLayout {
        Layout.fillWidth: true
        visible: root.installed
        spacing: 6

        MicButton {
            id: mic

            bridge: root.bridge
            key: "dictationChat"
            view: root
            nav: 0

            onTranscribed: function(text) {
                root.status = ""
                root.transcribed(text)
            }
            onFailed: function(message) {
                root.status = message
            }
        }

        FlatButton {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Escolher áudio")
            minWidth: 0
            enabled: !!root.bridge && root.bridge.connected && !root.bridge.workBusy && !mic.recording
            toolTipTitle: qsTrc("atelier", "Ditar de uma gravação já feita")
            toolTipDescription: qsTrc("atelier", "Uma gravação do celular ou do Gravador de Voz do Windows.")

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart
            navigation.column: 1

            onClicked: {
                root.status = ""
                mic.chooseAndTranscribe()
            }
        }
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.installed
        spacing: 6

        StyledDropdown {
            id: languagePicker

            Layout.fillWidth: true

            model: [{ "text": qsTrc("atelier", "Português"), "value": "pt" },
                    { "text": qsTrc("atelier", "Inglês"), "value": "en" },
                    { "text": qsTrc("atelier", "Automático (pt ou en)"), "value": "auto" }]
            currentIndex: root.languageIndex()

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart
            navigation.column: 2

            onActivated: function(index, value) {
                languagePicker.currentIndex = index
                root.bridge.setDictationLanguage(value)
            }
        }
    }

    // Sem o modelo: baixar (uma vez só)
    FlatButton {
        Layout.fillWidth: true

        visible: !root.installed && !root.downloading && !root.confirming && !!root.bridge && root.state.instalado === false
        text: qsTrc("atelier", "Baixar o ditado (cerca de %1 MB)").arg(root.sizeMb)
        minWidth: 0
        enabled: !!root.bridge && root.bridge.connected

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 1

        onClicked: root.confirming = true
    }

    Lbl {
        visible: root.confirming
        text: qsTrc("atelier", "Baixar cerca de %1 MB agora? É uma vez só; depois o ditado funciona sem internet, neste computador.").arg(root.sizeMb)
        maximumLineCount: 4
    }

    RowLayout {
        Layout.fillWidth: true
        visible: root.confirming
        spacing: 6

        FlatButton {
            Layout.fillWidth: true
            text: qsTrc("atelier", "Baixar")
            accentButton: true
            minWidth: 0
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 2
            navigation.column: 0
            onClicked: root.startDownload()
        }

        FlatButton {
            Layout.fillWidth: true
            text: qsTrc("atelier", "Agora não")
            minWidth: 0
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 2
            navigation.column: 1
            onClicked: root.confirming = false
        }
    }

    // Baixando: andamento e Cancelar
    RowLayout {
        Layout.fillWidth: true
        visible: root.downloading
        spacing: 6

        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Lbl {
                text: root.state.mensagem ? root.state.mensagem : qsTrc("atelier", "Baixando o ditado…")
                maximumLineCount: 2
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 6
                radius: 3
                color: ui.theme.buttonColor

                Rectangle {
                    width: parent.width * Math.max(0, Math.min(100, root.state.porcentagem || 0)) / 100
                    height: parent.height
                    radius: 3
                    color: ui.theme.accentColor
                }
            }
        }

        FlatButton {
            text: qsTrc("atelier", "Cancelar")
            minWidth: 0
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 3
            onClicked: root.bridge.cancelDictationDownload()
        }
    }

    Lbl {
        visible: root.status !== ""
        text: root.status
        maximumLineCount: 4
    }

    Lbl {
        text: root.installed ? qsTrc("atelier", "Toque no microfone, fale e toque de novo. Windows + H também dita direto na caixa.")
                             : qsTrc("atelier", "Dica: Windows + H dita direto na caixa de pedido.")
        dim: true
        maximumLineCount: 5
    }
}
