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

// Aba "Compor": ligar seções, harmonia, receitas, contraponto, versões e revisão. Tudo o que muda a música volta como
// proposta em vermelho (Aceitar ou Rejeitar); o que só informa aparece aqui mesmo.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 100

    property int section: 0
    property string selText: ""
    property string notice: ""          // erro ou aviso do último pedido
    property string info: ""            // resultado que não muda a música
    property var options: []            // opções devolvidas (ligar, rearmonizar, contraponto)
    property bool optionsApplied: false // a proposta pendente veio de uma destas opções
    property int optionsSection: 0      // a parte da aba que pediu as opções (0 ligar, 1 harmonia, 3 contraponto)

    // Ligar
    property string transitionMode: "inserir"
    property int bridgeMeasures: 4
    property int transVariants: 2
    property string transitionCommand: ""
    property var techniques: []
    property string technique: ""
    property string analysisText: ""
    readonly property int gap: root.bridge && root.bridge.marks.gap !== undefined ? root.bridge.marks.gap : 0

    // Harmonia
    property var styles: []
    property var treatments: []
    property string style: ""
    property string treatment: ""
    property string melodyPart: ""
    property string harmonyCommand: ""
    property string harmonyResult: ""

    // Receitas
    property var partItems: []          // as pautas da obra (para os seletores)
    property string partsKey: ""
    property var recipes: []
    property string recipeName: ""
    property var recipeDraft: null

    // Contraponto
    property var kinds: []
    property string kind: ""
    property string instrument: "violin"
    property string targetPart: ""
    property string details: ""
    property int counterVariants: 2

    // Versões
    property var versions: []
    property string versionName: ""
    property string versionNote: ""
    property string versionBranch: ""
    property string compareText: ""

    // Revisão
    property string reviewFocus: ""
    property var review: null

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    function partModel(withNone) {
        const list = withNone ? [{ text: qsTrc("atelier", "Pauta nova"), value: "" }] : [{ text: qsTrc("atelier", "A primeira pauta selecionada"), value: "" }]
        const parts = root.partItems
        for (let i = 0; i < parts.length; ++i) {
            list.push({ text: parts[i].name, value: parts[i].token })
        }
        return list
    }

    function instrumentModel() {
        const list = []
        const all = root.bridge ? root.bridge.instruments : []
        for (let i = 0; i < all.length; ++i) {
            list.push({ text: all[i].name, value: all[i].id })
        }
        return list
    }

    function dropdownModel(items, firstText) {
        const list = firstText ? [{ text: firstText, value: "" }] : []
        for (let i = 0; i < items.length; ++i) {
            list.push({ text: items[i].nome, value: items[i].id })
        }
        return list
    }

    function describeAnalysis(an) {
        if (!an) {
            return ""
        }
        let text = ""
        if (an.a) {
            text += qsTrc("atelier", "A termina em %1.").arg(an.a.tonalidade) + " "
        }
        if (an.b) {
            text += qsTrc("atelier", "B começa em %1.").arg(an.b.tonalidade) + " "
        }
        text += an.distancia_texto ? an.distancia_texto + "." : ""
        if (an.pivos && an.pivos.length > 0) {
            text += "\n" + qsTrc("atelier", "Acordes em comum: %1").arg(an.pivos.slice(0, 3).join("; "))
        }
        return text.trim()
    }

    function loadLists() {
        root.bridge.callTool("techniques", "GET", "/v1/transition/techniques", {}, {})
        root.bridge.callTool("styles", "GET", "/v1/harmony/styles", {}, {})
        root.bridge.callTool("kinds", "GET", "/v1/counterpoint/kinds", {}, {})
    }

    function loadRecipes() {
        root.bridge.callTool("recipes", "GET", "/v1/recipes", {}, {})
    }

    function loadVersions() {
        if (root.bridge.workId === "") {
            root.versions = []
            return
        }
        root.bridge.callTool("versions", "GET", "/v1/versions?work=" + encodeURIComponent(root.bridge.workId), {}, {})
    }

    function runTransition() {
        root.options = []
        root.analysisText = ""
        root.call("transition", "POST", "/v1/transition", {
                      "bridge_measures": root.bridgeMeasures, "mode": root.transitionMode, "variantes": root.transVariants,
                      "techniques": root.technique !== "" ? [root.technique] : [], "command": root.transitionCommand
                  }, { "busy": true, "label": qsTrc("atelier", "Escrevendo a ponte"), "selection": "transition", "context": true })
    }

    function runAnalyze() {
        root.harmonyResult = ""
        root.call("analyze", "POST", "/v1/harmony/analyze", { "tonalidade": "", "explain": true },
                  { "busy": true, "label": qsTrc("atelier", "Analisando a harmonia"), "selection": "all", "context": true })
    }

    function runReview() {
        root.review = null
        root.call("review", "POST", "/v1/review", { "foco": root.reviewFocus, "checagens": true },
                  { "busy": true, "label": qsTrc("atelier", "Revisando"), "selection": "all", "context": true })
    }

    function chooseOption(index) {
        if (root.optionsApplied && root.bridge.hasProposal) {
            root.bridge.rejectProposal()   // trocar de opção: a anterior sai e a nova entra
        }
        root.optionsApplied = root.bridge.applyOption(root.options[index])
    }

    function versionRegion(v) {
        // A passagem de uma versão guardada: posições e fichas das pautas
        const parts = []
        for (let i = 0; i < v.tokens.length; ++i) {
            if (v.tokens[i] !== "") {
                parts.push(v.tokens[i])
            }
        }
        return { first: v.start_index, last: v.end_index, parts: parts }
    }

    // Só para o teste automático (ATELIER_AUTOTEST_SECAO): abre numa parte da aba
    Component.onCompleted: {
        if (root.bridge && root.bridge.testSection >= 0) {
            root.section = root.bridge.testSection
        }
    }

    // Prepara a tela ao abrir
    onVisibleChanged: {
        if (visible && root.bridge) {
            root.loadLists()
            root.loadRecipes()
            root.loadVersions()
        }
    }

    onSectionChanged: {
        root.notice = ""
        if (root.section === 4) {
            root.loadVersions()
        } else if (root.section === 2) {
            root.loadRecipes()
        }
    }

    Timer {
        interval: 1000
        repeat: true
        running: root.visible && root.bridge
        triggeredOnStart: true
        onTriggered: {
            root.selText = root.bridge.selectionText()
            const parts = root.bridge.partList()
            const key = JSON.stringify(parts)
            if (key !== root.partsKey) {
                root.partsKey = key
                root.partItems = parts
            }
        }
    }

    onGapChanged: root.transitionMode = root.gap > 0 ? "preencher" : "inserir"

    Connections {
        target: root.bridge

        function onTransitionRequested() {
            root.section = 0   // o mapa da peça pediu para ligar duas seções
        }

        function onHasProposalChanged() {
            if (!root.bridge.hasProposal) {
                root.optionsApplied = false
            }
        }

        function onToolFinished(key, ok, data, message) {
            if (key === "techniques" && ok) {
                root.techniques = data
            } else if (key === "styles" && ok) {
                root.styles = data.estilos
                root.treatments = data.tratamentos
            } else if (key === "kinds" && ok) {
                root.kinds = data
                if (root.kind === "" && data.length > 0) {
                    root.kind = data[0].id
                }
            } else if (key === "transition" || key === "reharmonize" || key === "counterpoint") {
                root.options = ok ? data.opcoes : []
                root.optionsSection = key === "transition" ? 0 : (key === "reharmonize" ? 1 : 3)
                root.optionsApplied = false
                root.analysisText = ok && key === "transition" ? root.describeAnalysis(data.analise) : ""
                const warnings = ok && data.avisos ? data.avisos.join("\n") : ""
                root.notice = ok ? warnings : message
            } else if (key === "analyze") {
                root.notice = ok ? "" : message
                if (ok) {
                    let text = qsTrc("atelier", "Tonalidade: %1").arg(data.tonalidade) + "\n"
                    if (data.resumo) {
                        text += data.resumo + "\n"
                    }
                    if (data.explicacao) {
                        text += "\n" + data.explicacao + "\n"
                    }
                    const chords = data.acordes || []
                    const lines = []
                    for (let i = 0; i < chords.length && i < 24; ++i) {
                        lines.push(qsTrc("atelier", "c. %1: %2 (%3)").arg(chords[i].compasso).arg(chords[i].cifra).arg(chords[i].grau))
                    }
                    root.harmonyResult = text + lines.join("\n") + (data.aviso ? "\n" + data.aviso : "")
                }
            } else if (key === "next") {
                root.notice = ok ? "" : message
                if (ok) {
                    const lines = []
                    for (let i = 0; i < data.opcoes.length; ++i) {
                        const o = data.opcoes[i]
                        const chords = []
                        for (let j = 0; j < o.acordes.length; ++j) {
                            chords.push(o.acordes[j].cifra)
                        }
                        lines.push(qsTrc("atelier", "%1: %2").arg(o.titulo).arg(chords.join(" | ")) + (o.explicacao ? "\n" + o.explicacao : ""))
                    }
                    root.harmonyResult = qsTrc("atelier", "Depois de %1 (%2):").arg(data.ultimo_acorde).arg(data.tonalidade) + "\n\n" + lines.join("\n\n")
                }
            } else if (key === "recipes") {
                if (ok) {
                    root.recipes = data.receitas
                }
            } else if (key === "recipeApply" || key === "versionRestore") {
                root.notice = ok ? "" : message
                if (key === "versionRestore") {
                    root.loadVersions()
                }
            } else if (key === "recipeDescribe") {
                root.notice = ok ? "" : message
                root.recipeDraft = ok ? data : null
            } else if (key === "recipeSave" || key === "recipeDelete") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.recipeDraft = null
                    root.recipeName = ""
                    root.loadRecipes()
                }
            } else if (key === "versions") {
                if (ok) {
                    root.versions = data.versoes
                }
            } else if (key === "versionSave" || key === "versionDelete") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.versionName = ""
                    root.versionNote = ""
                    root.loadVersions()
                }
            } else if (key === "versionCompare") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.compareText = (data.resumo || []).join("\n")
                }
            } else if (key === "review") {
                root.notice = ok ? "" : message
                root.review = ok ? data : null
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
                model: [qsTrc("atelier", "Ligar"), qsTrc("atelier", "Harmonia"), qsTrc("atelier", "Receitas"),
                    qsTrc("atelier", "Contraponto"), qsTrc("atelier", "Versões"), qsTrc("atelier", "Revisar")]
                currentIndex: root.section
                navigationPanel: root.navigationPanel
                navigationRow: root.navigationRowStart
                onCurrentIndexChanged: root.section = currentIndex
            }

            Lbl {
                text: root.selText !== "" ? qsTrc("atelier", "Selecionado: %1").arg(root.selText) : qsTrc("atelier", "Nada selecionado no momento.")
                dim: true
            }

            NoticeStrip {
                text: root.notice
            }

            // ------------------------------------------------------------------------------------ Ligar
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 0
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Ligue duas seções com uma ponte. Selecione os últimos compassos da seção A e toque em Marcar A; depois os primeiros compassos da seção B e toque em Marcar B.")
                    dim: true
                    maximumLineCount: 6
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Marcar A")
                        view: root
                        nav: 1
                        onClicked: root.bridge.markTransition("a")
                    }

                    Btn {
                        text: qsTrc("atelier", "Marcar B")
                        view: root
                        nav: 2
                        onClicked: root.bridge.markTransition("b")
                    }

                    Btn {
                        text: qsTrc("atelier", "Limpar")
                        view: root
                        nav: 3
                        onClicked: root.bridge.clearMarks()
                    }
                }

                Lbl {
                    text: {
                        const m = root.bridge ? root.bridge.marks : ({})
                        const a = m.a ? m.a.text : qsTrc("atelier", "falta marcar")
                        const b = m.b ? m.b.text : qsTrc("atelier", "falta marcar")
                        return qsTrc("atelier", "Seção A: %1").arg(a) + "\n" + qsTrc("atelier", "Seção B: %1").arg(b)
                    }
                    bold: true
                }

                NoticeStrip {
                    text: root.bridge && root.bridge.marks.notice ? root.bridge.marks.notice : ""
                }

                Lbl {
                    text: qsTrc("atelier", "Como ligar")
                    bold: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Inserir compassos novos")
                        accentButton: root.transitionMode === "inserir"
                        view: root
                        nav: 4
                        onClicked: root.transitionMode = "inserir"
                    }

                    Btn {
                        text: root.gap > 0 ? qsTrc("atelier", "Preencher os %1 compassos entre A e B").arg(root.gap) : qsTrc("atelier", "Preencher o espaço entre A e B")
                        accentButton: root.transitionMode === "preencher"
                        enabled: root.gap > 0
                        view: root
                        nav: 5
                        onClicked: root.transitionMode = "preencher"
                    }
                }

                Stepper {
                    visible: root.transitionMode === "inserir"
                    label: qsTrc("atelier", "Compassos da ponte")
                    value: root.bridgeMeasures
                    from: 1
                    to: 16
                    view: root
                    nav: 6
                    onValueChanged: root.bridgeMeasures = value
                }

                Stepper {
                    label: qsTrc("atelier", "Opções para escolher")
                    value: root.transVariants
                    from: 1
                    to: 3
                    view: root
                    nav: 7
                    onValueChanged: root.transVariants = value
                }

                StyledDropdown {
                    id: techniquePicker

                    Layout.fillWidth: true

                    model: root.dropdownModel(root.techniques, qsTrc("atelier", "Técnica: o Atelier escolhe"))
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 8

                    onActivated: function(index, value) {
                        techniquePicker.currentIndex = index
                        root.technique = value
                    }
                }

                TextBox {
                    hint: qsTrc("atelier", "Pedido (opcional), ex.: termine suspenso")
                    view: root
                    nav: 9
                    value: root.transitionCommand
                    onValueChanged: root.transitionCommand = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Ligar as seções")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 10
                    onClicked: root.runTransition()
                }

                Lbl {
                    text: qsTrc("atelier", "Cada opção é uma chamada paga à IA e pode levar alguns minutos.")
                    dim: true
                }

                Lbl {
                    visible: root.analysisText !== ""
                    text: root.analysisText
                    maximumLineCount: 8
                }
            }

            // ------------------------------------------------------------------------------------ Harmonia
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 1
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Analise a harmonia do trecho selecionado (ou da obra toda, se nada estiver selecionado), troque os acordes ou veja o que pode vir depois.")
                    dim: true
                    maximumLineCount: 6
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Analisar a harmonia")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 20
                    onClicked: root.runAnalyze()
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Ver o que pode vir depois")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 21
                    onClicked: {
                        root.harmonyResult = ""
                        root.call("next", "POST", "/v1/harmony/next", { "measures": 4, "options": 3, "estilo": root.style, "command": "", "tonalidade": "" },
                                  { "busy": true, "label": qsTrc("atelier", "Pensando nos próximos acordes"), "selection": "range", "context": true })
                    }
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: qsTrc("atelier", "Rearmonizar")
                    bold: true
                }

                StyledDropdown {
                    id: stylePicker

                    Layout.fillWidth: true

                    model: root.dropdownModel(root.styles, qsTrc("atelier", "Estilo: livre"))
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 22

                    onActivated: function(index, value) {
                        stylePicker.currentIndex = index
                        root.style = value
                    }
                }

                StyledDropdown {
                    id: treatmentPicker

                    Layout.fillWidth: true

                    model: root.dropdownModel(root.treatments, qsTrc("atelier", "Tratamento: livre"))
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 23

                    onActivated: function(index, value) {
                        treatmentPicker.currentIndex = index
                        root.treatment = value
                    }
                }

                StyledDropdown {
                    id: melodyPicker

                    Layout.fillWidth: true

                    model: root.partModel(false)
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 24

                    onActivated: function(index, value) {
                        melodyPicker.currentIndex = index
                        root.melodyPart = value
                    }
                }

                Lbl {
                    text: qsTrc("atelier", "A pauta da melodia fica como está; só o acompanhamento muda.")
                    dim: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Pedido (opcional)")
                    view: root
                    nav: 25
                    value: root.harmonyCommand
                    onValueChanged: root.harmonyCommand = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Rearmonizar")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 26
                    onClicked: {
                        root.options = []
                        root.call("reharmonize", "POST", "/v1/harmony/reharmonize",
                                  { "estilo": root.style, "tratamento": root.treatment, "command": root.harmonyCommand, "melody_part": root.melodyPart, "variantes": 1 },
                                  { "busy": true, "label": qsTrc("atelier", "Rearmonizando"), "selection": "range", "context": true })
                    }
                }

                Lbl {
                    visible: root.harmonyResult !== ""
                    text: root.harmonyResult
                    maximumLineCount: 60
                }
            }

            // ------------------------------------------------------------------------------------ Receitas
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 2
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Receitas são jeitos prontos de escrever (textura, instrumentos, dinâmica). Selecione os compassos e aplique uma.")
                    dim: true
                    maximumLineCount: 5
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Orquestrar")
                        accentButton: root.bridge && root.bridge.mode === "orquestrar"
                        view: root
                        nav: 40
                        onClicked: root.bridge.mode = "orquestrar"
                    }

                    Btn {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Editar")
                        accentButton: root.bridge && root.bridge.mode === "editar"
                        view: root
                        nav: 41
                        onClicked: root.bridge.mode = "editar"
                    }
                }

                Repeater {
                    model: root.recipes

                    delegate: ColumnLayout {
                        id: recipe

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: recipe.modelData.nome + (recipe.modelData.origem === "minha" ? qsTrc("atelier", " (sua)") : "")
                            bold: true
                        }

                        Lbl {
                            text: recipe.modelData.descricao
                            dim: true
                            maximumLineCount: 4
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Aplicar")
                                enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                                accessible.name: qsTrc("atelier", "Aplicar a receita: %1").arg(recipe.modelData.nome)
                                view: root
                                nav: 50 + recipe.index * 2
                                onClicked: root.call("recipeApply", "POST", "/v1/recipes/" + encodeURIComponent(recipe.modelData.id) + "/apply",
                                                     { "mode": root.bridge.mode, "parametros": ({}), "command": "" },
                                                     { "busy": true, "label": qsTrc("atelier", "Aplicando a receita"), "selection": "range", "context": true,
                                                         "formation": true, "apply": "proposal" })
                            }

                            Btn {
                                visible: recipe.modelData.origem === "minha"
                                text: qsTrc("atelier", "Apagar")
                                accessible.name: qsTrc("atelier", "Apagar a receita: %1").arg(recipe.modelData.nome)
                                view: root
                                nav: 51 + recipe.index * 2
                                onClicked: root.call("recipeDelete", "DELETE", "/v1/recipes/" + encodeURIComponent(recipe.modelData.id), {}, {})
                            }
                        }
                    }
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: qsTrc("atelier", "Guardar o trecho selecionado como receita")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Nome da receita (opcional)")
                    view: root
                    nav: 42
                    value: root.recipeName
                    onValueChanged: root.recipeName = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Descrever o trecho")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 43
                    onClicked: root.call("recipeDescribe", "POST", "/v1/recipes/describe", { "nome": root.recipeName },
                                         { "busy": true, "label": qsTrc("atelier", "Descrevendo o trecho"), "selection": "range", "context": true })
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.recipeDraft !== null
                    spacing: 4

                    Lbl {
                        text: root.recipeDraft ? root.recipeDraft.nome : ""
                        bold: true
                    }

                    Lbl {
                        text: root.recipeDraft ? root.recipeDraft.descricao : ""
                        maximumLineCount: 6
                    }

                    Btn {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Guardar esta receita")
                        accentButton: true
                        view: root
                        nav: 44
                        onClicked: {
                            const draft = Object.assign({}, root.recipeDraft)
                            delete draft.origem
                            delete draft.salva
                            root.call("recipeSave", "PUT", "/v1/recipes/" + encodeURIComponent(draft.id), draft, {})
                        }
                    }
                }
            }

            // ------------------------------------------------------------------------------------ Contraponto
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 3
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Acrescente uma voz nova contra o trecho selecionado.")
                    dim: true
                }

                StyledDropdown {
                    id: kindPicker

                    Layout.fillWidth: true

                    model: root.dropdownModel(root.kinds, "")
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 60

                    onActivated: function(index, value) {
                        kindPicker.currentIndex = index
                        root.kind = value
                    }
                }

                StyledDropdown {
                    id: instrumentPicker

                    Layout.fillWidth: true

                    model: root.instrumentModel()
                    currentIndex: -1
                    indeterminateText: qsTrc("atelier", "Instrumento da voz nova")

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 61

                    onActivated: function(index, value) {
                        instrumentPicker.currentIndex = index
                        root.instrument = value
                    }
                }

                StyledDropdown {
                    id: targetPicker

                    Layout.fillWidth: true

                    model: root.partModel(true)
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 62

                    onActivated: function(index, value) {
                        targetPicker.currentIndex = index
                        root.targetPart = value
                    }
                }

                TextBox {
                    hint: qsTrc("atelier", "Detalhes (opcional)")
                    view: root
                    nav: 63
                    value: root.details
                    onValueChanged: root.details = value
                }

                Stepper {
                    label: qsTrc("atelier", "Opções para escolher")
                    value: root.counterVariants
                    from: 1
                    to: 3
                    view: root
                    nav: 64
                    onValueChanged: root.counterVariants = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Escrever a voz")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 66
                    onClicked: {
                        root.options = []
                        root.call("counterpoint", "POST", "/v1/counterpoint",
                                  { "kind": root.kind, "instrument": root.instrument, "target_part": root.targetPart, "details": root.details, "command": "", "variantes": root.counterVariants },
                                  { "busy": true, "label": qsTrc("atelier", "Escrevendo a voz nova"), "selection": "range", "context": true })
                    }
                }
            }

            // ------------------------------------------------------------------------------------ Versões
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 4
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Guarde uma foto de um trecho antes de mexer, compare com o que está agora e volte quando quiser.")
                    dim: true
                    maximumLineCount: 5
                }

                TextBox {
                    hint: qsTrc("atelier", "Nome da versão")
                    view: root
                    nav: 80
                    value: root.versionName
                    onValueChanged: root.versionName = value
                }

                TextBox {
                    hint: qsTrc("atelier", "Anotação (opcional)")
                    view: root
                    nav: 81
                    value: root.versionNote
                    onValueChanged: root.versionNote = value
                }

                TextBox {
                    hint: qsTrc("atelier", "Ramo (opcional, ex.: ideia B)")
                    view: root
                    nav: 82
                    value: root.versionBranch
                    onValueChanged: root.versionBranch = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Guardar versão do trecho selecionado")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && root.bridge.workId !== ""
                    view: root
                    nav: 83
                    onClicked: root.call("versionSave", "POST", "/v1/versions",
                                         { "work_id": root.bridge.workId, "name": root.versionName, "branch": root.versionBranch !== "" ? root.versionBranch : "principal", "note": root.versionNote },
                                         { "selection": "all" })
                }

                Lbl {
                    visible: root.bridge && root.bridge.workId === ""
                    text: qsTrc("atelier", "Abra uma partitura para guardar versões.")
                    dim: true
                }

                Repeater {
                    model: root.versions

                    delegate: ColumnLayout {
                        id: version

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: version.modelData.name
                            bold: true
                        }

                        Lbl {
                            text: qsTrc("atelier", "Ramo %1 · compassos %2 a %3 · %4").arg(version.modelData.branch).arg(version.modelData.start_measure)
                                  .arg(version.modelData.end_measure).arg(version.modelData.created.substring(0, 10))
                                  + (version.modelData.note ? "\n" + version.modelData.note : "")
                            dim: true
                            maximumLineCount: 4
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Comparar com agora")
                                enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                                accessible.name: qsTrc("atelier", "Comparar a versão %1 com o que está agora").arg(version.modelData.name)
                                view: root
                                nav: 90 + version.index * 3
                                onClicked: {
                                    root.compareText = ""
                                    const region = root.versionRegion(version.modelData)
                                    root.call("versionCompare", "POST", "/v1/versions/compare",
                                              { "work_id": root.bridge.workId, "a": version.modelData.id, "so_diferencas": true },
                                              { "selection": "region", "selectionField": "atual", "first": region.first, "last": region.last, "parts": region.parts })
                                }
                            }

                            Btn {
                                text: qsTrc("atelier", "Restaurar")
                                enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                                accessible.name: qsTrc("atelier", "Restaurar a versão %1").arg(version.modelData.name)
                                view: root
                                nav: 91 + version.index * 3
                                onClicked: {
                                    const region = root.versionRegion(version.modelData)
                                    root.call("versionRestore", "POST", "/v1/versions/restore",
                                              { "work_id": root.bridge.workId, "id": version.modelData.id },
                                              { "busy": true, "label": qsTrc("atelier", "Restaurando a versão"), "selection": "region", "selectionField": "foto_antes",
                                                  "first": region.first, "last": region.last, "parts": region.parts, "apply": "proposal" })
                                }
                            }

                            Btn {
                                text: qsTrc("atelier", "Apagar")
                                accessible.name: qsTrc("atelier", "Apagar a versão %1").arg(version.modelData.name)
                                view: root
                                nav: 92 + version.index * 3
                                onClicked: root.call("versionDelete", "DELETE", "/v1/versions/" + encodeURIComponent(version.modelData.id) + "?work=" + encodeURIComponent(root.bridge.workId), {}, {})
                            }
                        }
                    }
                }

                Lbl {
                    visible: root.versions.length === 0 && root.bridge && root.bridge.workId !== ""
                    text: qsTrc("atelier", "Nenhuma versão guardada ainda.")
                    dim: true
                }

                Lbl {
                    visible: root.compareText !== ""
                    text: root.compareText
                    maximumLineCount: 20
                }
            }

            // ------------------------------------------------------------------------------------ Revisar
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 5
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "O Atelier lê o trecho e comenta o que vê (extensão, equilíbrio, respiração...). Ele só comenta: nada muda na partitura sem você pedir.")
                    dim: true
                    maximumLineCount: 6
                }

                TextBox {
                    hint: qsTrc("atelier", "Olhar para o quê? (opcional)")
                    view: root
                    nav: 110
                    value: root.reviewFocus
                    onValueChanged: root.reviewFocus = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Revisar")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.toolBusy
                    view: root
                    nav: 111
                    onClicked: root.runReview()
                }

                Lbl {
                    visible: root.review !== null
                    text: root.review ? root.review.resumo : ""
                    maximumLineCount: 6
                }

                Repeater {
                    model: root.review ? root.review.comentarios : []

                    delegate: ColumnLayout {
                        id: comment

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: (comment.modelData.compasso_inicio ? qsTrc("atelier", "c. %1").arg(comment.modelData.compasso_inicio)
                                   + (comment.modelData.compasso_fim && comment.modelData.compasso_fim !== comment.modelData.compasso_inicio ? "–" + comment.modelData.compasso_fim : "") + " · " : "")
                                  + comment.modelData.pauta + " · " + comment.modelData.gravidade
                            bold: true
                        }

                        Lbl {
                            text: comment.modelData.texto
                            maximumLineCount: 6
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                visible: comment.modelData.compasso_inicio > 0
                                text: qsTrc("atelier", "Ir para os compassos")
                                view: root
                                nav: 120 + comment.index * 2
                                onClicked: root.bridge.selectMeasuresByNumber(comment.modelData.compasso_inicio, comment.modelData.compasso_fim || comment.modelData.compasso_inicio)
                            }

                            Btn {
                                visible: comment.modelData.sugestao !== ""
                                text: qsTrc("atelier", "Corrigir")
                                accessible.name: qsTrc("atelier", "Corrigir: %1").arg(comment.modelData.texto)
                                view: root
                                nav: 121 + comment.index * 2
                                onClicked: {
                                    if (comment.modelData.compasso_inicio > 0) {
                                        root.bridge.selectMeasuresByNumber(comment.modelData.compasso_inicio, comment.modelData.compasso_fim || comment.modelData.compasso_inicio)
                                    }
                                    root.bridge.sendCommandToChat(comment.modelData.sugestao, "editar")
                                }
                            }
                        }
                    }
                }
            }

            // Opções devolvidas pelo cérebro (ligar, rearmonizar, contraponto)
            Lbl {
                visible: root.options.length > 0 && root.section === root.optionsSection
                text: qsTrc("atelier", "Escolha uma opção. Ela entra em vermelho; Aceitar a mantém e Rejeitar desfaz. Para ver outra opção, escolha de novo.")
                bold: true
            }

            OptionsList {
                visible: root.section === root.optionsSection
                options: root.options
                view: root
                nav: 200
                onApply: function(index) {
                    root.chooseOption(index)
                }
            }
        }
    }
}
