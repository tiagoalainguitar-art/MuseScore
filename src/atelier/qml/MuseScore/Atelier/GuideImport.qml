/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Guia feito no chat do Claude (aba Biblioteca, parte Guia): copiar o texto pronto que se cola no chat junto com o livro,
// importar o arquivo .md que o chat devolveu, conferir a prévia (cada regra com caixa de marcar e Editar), escolher entre
// acrescentar e substituir, e aprovar. Nada muda no guia antes de Aprovar.
ColumnLayout {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 0
    property var guides: []                 // os assuntos (id, nome) da lista do guia

    property string topic: ""               // vazio: o chat escolhe o assunto
    property bool inParts: false
    property int part: 1
    property int parts: 2
    property var preview: null              // a prévia do cérebro
    property var selected: ({})             // n -> marcada
    property string mode: "acrescentar"
    property bool suggestRules: false
    property int editing: 0                 // a regra em edição (0: nenhuma)
    property string editText: ""
    property string editSource: ""
    property string editExample: ""
    property string editWarning: ""
    property string notice: ""
    property string info: ""

    signal imported()                       // o guia mudou: a lista de assuntos precisa ser relida

    // As funções dos botões (o teste da tela chama as mesmas).
    function copyPrompt() {
        let query = []
        if (root.topic !== "") {
            query.push("assunto=" + encodeURIComponent(root.topic))
        }
        if (root.inParts) {
            query.push("parte=" + root.part)
            query.push("de=" + Math.max(root.part, root.parts))
        }
        root.call("guidePrompt", "GET", "/v1/guides/prompt" + (query.length > 0 ? "?" + query.join("&") : ""), {})
    }

    function previewFiles(paths) {
        if (paths.length === 0) {
            return
        }
        const files = []
        for (let i = 0; i < paths.length; ++i) {
            files.push({ "caminho": paths[i] })
        }
        root.preview = null
        root.call("guidePreview", "POST", "/v1/guides/import/preview", { "arquivos": files, "assunto": root.topic })
    }

    function chooseAndPreview() {
        root.previewFiles(root.bridge.chooseFiles(qsTrc("atelier", "Escolha o guia que o chat escreveu (um ou mais arquivos, um por parte)"),
                                                  [qsTrc("atelier", "Guia do chat (*.md *.txt)")]))
    }

    function marked() {
        const list = []
        const rules = root.preview ? root.preview.regras : []
        for (let i = 0; i < rules.length; ++i) {
            if (rules[i].estado !== "erro" && root.selected[rules[i].n] === true) {
                list.push(rules[i].n)
            }
        }
        return list
    }

    function toggle(n) {
        const copy = Object.assign({}, root.selected)
        copy[n] = !(copy[n] === true)
        root.selected = copy
    }

    function startEdit(rule) {
        root.editing = rule.n
        root.editText = rule.texto
        root.editSource = rule.fonte
        root.editExample = rule.exemplo || ""
        root.editWarning = rule.aviso || ""
    }

    function saveEdit() {
        const edits = {}
        edits[String(root.editing)] = { "texto": root.editText, "fonte": root.editSource, "exemplo": root.editExample, "aviso": root.editWarning }
        root.call("guideEdit", "POST", "/v1/guides/import/" + encodeURIComponent(root.preview.previa_id) + "/edit", { "edicoes": edits })
    }

    function approve() {
        root.call("guideCommit", "POST", "/v1/guides/import/commit",
                  { "previa_id": root.preview.previa_id, "aprovadas": root.marked(), "modo": root.mode, "sugerir_regras": root.suggestRules })
    }

    function discard() {
        if (root.preview) {
            root.call("guideDiscard", "DELETE", "/v1/guides/import/" + encodeURIComponent(root.preview.previa_id), {})
        }
        root.preview = null
        root.editing = 0
    }

    function call(key, verb, path, body) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, {})
    }

    // A prévia nova (ou conferida de novo depois de uma edição): as marcas do compositor ficam; regra nova usa o padrão do cérebro.
    function takePreview(data, keepMarks) {
        const marks = {}
        for (let i = 0; i < data.regras.length; ++i) {
            const r = data.regras[i]
            const kept = keepMarks && root.selected[r.n] !== undefined && r.n !== root.editing
            marks[r.n] = r.estado === "erro" ? false : (kept ? root.selected[r.n] : r.aprovada_padrao === true)
        }
        root.selected = marks
        root.preview = data
        if (!keepMarks) {
            root.mode = data.existente && data.existente.existe ? "acrescentar" : "substituir"
        }
    }

    function topicModel() {
        const list = [{ "text": qsTrc("atelier", "Assunto: o chat escolhe"), "value": "" }]
        for (let i = 0; i < root.guides.length; ++i) {
            list.push({ "text": root.guides[i].nome, "value": root.guides[i].id })
        }
        return list
    }

    function countsText(p) {
        return qsTrc("atelier", "%1 boa(s) · %2 repetida(s) · %3 com problema").arg(p.contagem.boas).arg(p.contagem.repetidas).arg(p.contagem.com_problema)
    }

    function partsText(p) {
        if (!p.partes || !p.partes.total) {
            return ""
        }
        let text = qsTrc("atelier", "Partes lidas: %1 de %2").arg(p.partes.lidas.join(", ")).arg(p.partes.total)
        if (p.partes.faltam && p.partes.faltam.length > 0) {
            text += " · " + qsTrc("atelier", "faltam: %1").arg(p.partes.faltam.join(", "))
        }
        return text
    }

    Layout.fillWidth: true
    spacing: 8

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "guidePrompt") {
                if (ok) {
                    root.bridge.copyToClipboard(data.texto)
                    root.info = qsTrc("atelier", "Copiado. No chat do Claude, anexe o livro (ou o capítulo) e cole este texto.")
                } else {
                    root.notice = message
                }
            } else if (key === "guidePreview") {
                if (ok) {
                    root.editing = 0
                    root.takePreview(data, false)
                } else {
                    root.notice = message
                }
            } else if (key === "guideEdit") {
                if (ok) {
                    root.takePreview(data, true)
                    root.editing = 0
                } else {
                    root.notice = message
                }
            } else if (key === "guideCommit") {
                if (ok) {
                    root.info = data.mensagem
                    root.preview = null
                    root.imported()
                } else {
                    root.notice = message
                }
            }
        }
    }

    Lbl {
        text: qsTrc("atelier", "Guia feito no chat do Claude")
        bold: true
    }

    Lbl {
        text: qsTrc("atelier", "O chat do Claude (no navegador) lê o livro e escreve o guia. Copie o texto pronto, cole no chat junto com o livro, salve a resposta num arquivo .md e importe aqui.")
        dim: true
        maximumLineCount: 6
    }

    StyledDropdown {
        id: topicPicker

        Layout.fillWidth: true

        model: root.topicModel()
        currentIndex: 0

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart

        onActivated: function(index, value) {
            topicPicker.currentIndex = index
            root.topic = value
        }
    }

    CheckBox {
        Layout.fillWidth: true

        text: qsTrc("atelier", "O livro vai em partes (um pedido por parte)")
        checked: root.inParts
        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRowStart + 1
        onClicked: root.inParts = !root.inParts
    }

    Stepper {
        visible: root.inParts
        label: qsTrc("atelier", "Esta é a parte")
        value: root.part
        from: 1
        to: 30
        view: root
        nav: 2
        onValueChanged: root.part = value
    }

    Stepper {
        visible: root.inParts
        label: qsTrc("atelier", "De quantas partes")
        value: root.parts
        from: 1
        to: 30
        view: root
        nav: 3
        onValueChanged: root.parts = value
    }

    Btn {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Copiar o texto para o chat")
        enabled: !!root.bridge && root.bridge.connected
        view: root
        nav: 4
        onClicked: root.copyPrompt()
    }

    Btn {
        Layout.fillWidth: true

        text: qsTrc("atelier", "Importar guia do chat")
        accentButton: true
        enabled: !!root.bridge && root.bridge.connected && !root.bridge.workBusy
        view: root
        nav: 5
        onClicked: root.chooseAndPreview()
    }

    NoticeStrip {
        text: root.notice
    }

    Lbl {
        visible: root.info !== ""
        text: root.info
        bold: true
        maximumLineCount: 6
    }

    // ------------------------------------------------------------------------ a prévia
    ColumnLayout {
        Layout.fillWidth: true
        visible: root.preview !== null
        spacing: 6

        SeparatorLine {
            Layout.fillWidth: true
        }

        Lbl {
            text: root.preview ? qsTrc("atelier", "Prévia: guia de %1").arg(root.preview.assunto_nome) : ""
            bold: true
        }

        Lbl {
            text: root.preview ? root.preview.livros.join("; ") + (root.partsText(root.preview) !== "" ? "\n" + root.partsText(root.preview) : "")
                                 + "\n" + root.countsText(root.preview) : ""
            maximumLineCount: 8
        }

        NoticeStrip {
            text: root.preview ? root.preview.problemas.concat(root.preview.avisos).join("\n") : ""
            lines: 30
        }

        Lbl {
            text: qsTrc("atelier", "O Atelier confere só o formato. Confira no livro as páginas das regras mais importantes.")
            dim: true
            maximumLineCount: 4
        }

        Repeater {
            model: root.preview ? root.preview.regras : []

            delegate: ColumnLayout {
                id: rule

                required property var modelData
                required property int index

                readonly property bool broken: rule.modelData.estado === "erro"

                Layout.fillWidth: true
                spacing: 2

                SeparatorLine {
                    Layout.fillWidth: true
                    opacity: 0.5
                }

                CheckBox {
                    Layout.fillWidth: true

                    visible: !rule.broken
                    text: rule.modelData.n + ". " + rule.modelData.texto
                    checked: root.selected[rule.modelData.n] === true
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 20 + rule.index * 2
                    onClicked: root.toggle(rule.modelData.n)
                }

                Lbl {
                    visible: rule.broken
                    text: rule.modelData.n + ". " + rule.modelData.texto
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    text: qsTrc("atelier", "Fonte: %1").arg(rule.modelData.fonte !== "" ? rule.modelData.fonte : "—")
                          + (rule.modelData.exemplo ? "\n" + qsTrc("atelier", "Exemplo: %1").arg(rule.modelData.exemplo) : "")
                          + (rule.modelData.aviso ? "\n" + qsTrc("atelier", "Atenção: %1").arg(rule.modelData.aviso) : "")
                    dim: true
                    maximumLineCount: 8
                }

                Lbl {
                    visible: rule.modelData.estado === "repetida" || rule.broken || rule.modelData.avisos.length > 0
                    text: rule.broken ? qsTrc("atelier", "Com problema (não entra): %1").arg(rule.modelData.problemas.join("; "))
                                      : (rule.modelData.estado === "repetida"
                                         ? (rule.modelData.ja_no_guia ? qsTrc("atelier", "Repetida: já está no guia.") : qsTrc("atelier", "Repetida: igual à regra %1.").arg(rule.modelData.repetida_de))
                                         : "") + (rule.modelData.avisos.length > 0 ? (rule.modelData.estado === "repetida" ? "\n" : "") + rule.modelData.avisos.join("; ") : "")
                    bold: rule.broken
                    maximumLineCount: 6
                }

                Btn {
                    visible: root.editing !== rule.modelData.n
                    text: qsTrc("atelier", "Editar")
                    accessible.name: qsTrc("atelier", "Editar a regra %1").arg(rule.modelData.n)
                    view: root
                    nav: 21 + rule.index * 2
                    onClicked: root.startEdit(rule.modelData)
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.editing === rule.modelData.n
                    spacing: 4

                    TextBox {
                        hint: qsTrc("atelier", "Texto da regra")
                        value: root.editText
                        view: root
                        nav: 21 + rule.index * 2
                        onValueChanged: root.editText = value
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Fonte (livro e página)")
                        value: root.editSource
                        view: root
                        nav: 21 + rule.index * 2
                        onValueChanged: root.editSource = value
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Exemplo (opcional)")
                        value: root.editExample
                        view: root
                        nav: 21 + rule.index * 2
                        onValueChanged: root.editExample = value
                    }

                    TextBox {
                        hint: qsTrc("atelier", "Atenção (opcional)")
                        value: root.editWarning
                        view: root
                        nav: 21 + rule.index * 2
                        onValueChanged: root.editWarning = value
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Btn {
                            text: qsTrc("atelier", "Conferir de novo")
                            accentButton: true
                            view: root
                            nav: 21 + rule.index * 2
                            onClicked: root.saveEdit()
                        }

                        Btn {
                            text: qsTrc("atelier", "Desistir")
                            view: root
                            nav: 21 + rule.index * 2
                            onClicked: root.editing = 0
                        }
                    }
                }
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        Lbl {
            visible: !!root.preview && root.preview.existente && root.preview.existente.existe
            text: root.preview && root.preview.existente ? qsTrc("atelier", "Já existe um guia de %1 com %2 regra(s).").arg(root.preview.assunto_nome).arg(root.preview.existente.regras) : ""
            bold: true
        }

        Flow {
            Layout.fillWidth: true
            visible: !!root.preview && root.preview.existente && root.preview.existente.existe
            spacing: 6

            Btn {
                text: qsTrc("atelier", "Acrescentar ao guia que já existe")
                accentButton: root.mode === "acrescentar"
                view: root
                nav: 10
                onClicked: root.mode = "acrescentar"
            }

            Btn {
                text: qsTrc("atelier", "Substituir")
                accentButton: root.mode === "substituir"
                view: root
                nav: 11
                onClicked: root.mode = "substituir"
            }
        }

        Lbl {
            visible: !!root.preview && root.preview.existente && root.preview.existente.existe
            text: qsTrc("atelier", "A versão de agora fica guardada; dá para voltar a ela depois.")
            dim: true
        }

        CheckBox {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Também sugerir estas regras como regras minhas (para aprovar na parte Regras)")
            checked: root.suggestRules
            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 12
            onClicked: root.suggestRules = !root.suggestRules
        }

        Btn {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Aprovar e importar as marcadas (%1)").arg(root.marked().length)
            accentButton: true
            enabled: !!root.bridge && root.bridge.connected && root.marked().length > 0
            view: root
            nav: 13
            onClicked: root.approve()
        }

        Btn {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Cancelar a importação")
            view: root
            nav: 14
            onClicked: root.discard()
        }
    }
}
