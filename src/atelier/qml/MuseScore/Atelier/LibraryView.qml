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

// Aba "Biblioteca": a pasta de livros e partituras, a busca com citação, o guia, as regras e o gosto do compositor.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 2000

    property int section: 0
    readonly property var sectionNames: [qsTrc("atelier", "Livros"), qsTrc("atelier", "Guia"), qsTrc("atelier", "Regras"), qsTrc("atelier", "Meu gosto")]
    property string notice: ""
    property string info: ""

    // Biblioteca
    property var library: null
    property string query: ""
    property var results: null
    property string jobSummary: ""

    // Guia
    property var guides: []
    property var estimate: null
    property string guideId: ""
    property string guideName: ""
    property string guideText: ""
    property bool guideOpen: false
    property string confirmGenerate: ""     // o assunto importado do chat que o compositor mandou gerar (pede confirmação)
    property string restoreTopic: ""        // "Voltar à versão anterior": o assunto
    property var restoreVersion: null       // ... e a versão mais nova guardada
    readonly property alias guideImport: guideImport   // só para o teste da tela

    // Regras
    property var rules: []
    property bool showRejected: false
    property string ruleText: ""
    property var interpretation: null
    property string suggestTopic: ""
    property string editingRule: ""
    property string editRuleText: ""

    // Gosto
    property var taste: null
    property string tasteText: ""
    property string editingItem: ""
    property string editItemText: ""

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    function loadAll() {
        root.bridge.callTool("library", "GET", "/v1/library", {}, {})
        root.bridge.callTool("guide", "GET", "/v1/library/guide", {}, {})
        root.bridge.callTool("rules", "GET", "/v1/library/rules", {}, {})
        root.bridge.callTool("taste", "GET", "/v1/taste", {}, {})
        root.bridge.startJob("", {})   // se já havia uma tarefa rodando, volta a acompanhá-la
    }

    function runSearch() {
        root.results = null
        root.call("search", "GET", "/v1/library/search?q=" + encodeURIComponent(root.query) + "&limite=8", {}, {})
    }

    function rulesBy(state) {
        const list = []
        for (let i = 0; i < root.rules.length; ++i) {
            if (root.rules[i].estado === state) {
                list.push(root.rules[i])
            }
        }
        return list
    }

    function guideModel() {
        const list = []
        for (let i = 0; i < root.guides.length; ++i) {
            list.push({ text: root.guides[i].nome, value: root.guides[i].id })
        }
        return list
    }

    // O guia veio (todo ou em parte) do chat: gerar de novo troca as regras importadas.
    function imported(guide) {
        return guide.existe && guide.origem !== null && guide.origem !== undefined && guide.origem !== "gerado"
    }

    function generateGuide(guide, confirmed) {
        if (root.imported(guide) && !confirmed) {
            root.confirmGenerate = guide.id
            return
        }
        root.confirmGenerate = ""
        root.jobSummary = ""
        root.bridge.startJob("/v1/library/guide/generate", confirmed ? { "assuntos": [guide.id], "substituir_importado": true } : { "assuntos": [guide.id] })
    }

    function originText(origin) {
        return origin === "importado do chat" ? qsTrc("atelier", "importado do chat")
                                              : (origin === "gerado + importado do chat" ? qsTrc("atelier", "gerado + importado do chat") : origin)
    }

    function sourceKind(kind) {
        return kind === "livro" ? qsTrc("atelier", "Livro") : (kind === "propria" ? qsTrc("atelier", "Sua obra") : qsTrc("atelier", "Partitura"))
    }

    function summarize(job) {
        if (!job || !job.resultado) {
            return ""
        }
        const r = job.resultado
        const lines = []
        if (job.tipo === "indexar") {
            lines.push(qsTrc("atelier", "Novos: %1 · atualizados: %2 · iguais: %3 · tirados: %4").arg(r.novas).arg(r.atualizadas).arg(r.iguais).arg(r.removidas))
            if (r.sem_texto && r.sem_texto.length > 0) {
                lines.push(qsTrc("atelier", "Sem texto para ler (escaneados): %1").arg(r.sem_texto.join(", ")))
            }
            if (r.erros && r.erros.length > 0) {
                lines.push(r.erros.join("\n"))
            }
        } else if (job.tipo === "guia") {
            for (let i = 0; r.gerados && i < r.gerados.length; ++i) {
                const g = r.gerados[i]
                lines.push(qsTrc("atelier", "%1: %2 regras, de %3 trechos").arg(g.topico).arg(g.regras).arg(g.trechos) + (g.aviso ? " (" + g.aviso + ")" : ""))
            }
            const more = (r.avisos || []).concat(r.erros || [])
            if (more.length > 0) {
                lines.push(more.join("\n"))
            }
        }
        return lines.join("\n")
    }

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.loadAll()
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

    Connections {
        target: root.bridge

        function onToolFinished(key, ok, data, message) {
            if (key === "library") {
                if (ok) {
                    root.library = data
                }
            } else if (key === "pasta") {
                root.notice = ok ? "" : message
                root.info = ok ? message : ""
                root.bridge.callTool("library", "GET", "/v1/library", {}, {})
            } else if (key === "job") {
                root.notice = ok ? "" : message
                root.jobSummary = ok ? root.summarize(data) : ""
                root.bridge.callTool("library", "GET", "/v1/library", {}, {})
                root.bridge.callTool("guide", "GET", "/v1/library/guide", {}, {})
            } else if (key === "search") {
                root.notice = ok ? "" : message
                root.results = ok ? data.resultados : null
            } else if (key === "own" || key === "sourceRemove") {
                root.notice = ok ? "" : message
                root.info = ok ? (key === "own" ? qsTrc("atelier", "A obra foi para a biblioteca.") : qsTrc("atelier", "Tirei da biblioteca. O arquivo continua no seu computador.")) : ""
                root.bridge.callTool("library", "GET", "/v1/library", {}, {})
            } else if (key === "guide") {
                if (ok) {
                    root.guides = data.assuntos
                    root.estimate = data.estimativa
                    if (root.suggestTopic === "" && data.assuntos.length > 0) {
                        root.suggestTopic = data.assuntos[0].id
                    }
                }
            } else if (key === "guideRead") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.guideId = data.id
                    root.guideName = data.nome
                    root.guideText = data.texto
                    root.guideOpen = true
                }
            } else if (key === "guideVersions") {
                root.notice = ok ? "" : message
                root.restoreVersion = ok && data.versoes.length > 0 ? data.versoes[0] : null
                if (ok && data.versoes.length === 0) {
                    root.restoreTopic = ""
                    root.notice = qsTrc("atelier", "Não há versão anterior guardada deste guia.")
                }
            } else if (key === "guideRestore") {
                root.notice = ok ? "" : message
                root.info = ok ? data.mensagem : ""
                root.restoreTopic = ""
                root.restoreVersion = null
                root.bridge.callTool("guide", "GET", "/v1/library/guide", {}, {})
            } else if (key === "guideSave" || key === "guideDelete") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.guideOpen = false
                    root.bridge.callTool("guide", "GET", "/v1/library/guide", {}, {})
                }
            } else if (key === "rules") {
                if (ok) {
                    root.rules = data.regras
                }
            } else if (key === "ruleInterpret") {
                root.notice = ok ? "" : message
                root.interpretation = ok ? data : null
            } else if (key === "ruleSuggest") {
                root.notice = ok ? (data.aviso ? data.aviso : "") : message
                root.info = ok ? qsTrc("atelier", "%1 regra(s) nova(s) para você aprovar ou recusar.").arg(data.criadas.length) : ""
                root.bridge.callTool("rules", "GET", "/v1/library/rules", {}, {})
            } else if (key === "ruleCreate") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.ruleText = ""
                    root.interpretation = null
                }
                root.bridge.callTool("rules", "GET", "/v1/library/rules", {}, {})
            } else if (key === "ruleAct") {
                root.notice = ok ? "" : message
                root.editingRule = ""
                root.bridge.callTool("rules", "GET", "/v1/library/rules", {}, {})
            } else if (key === "taste") {
                if (ok) {
                    root.taste = data
                }
            } else if (key === "tasteAct" || key === "tasteSummarize") {
                root.notice = ok ? "" : message
                if (ok && key === "tasteAct") {
                    root.tasteText = ""
                    root.editingItem = ""
                }
                root.bridge.callTool("taste", "GET", "/v1/taste", {}, {})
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
                text: root.notice !== "" ? root.notice : (root.library && root.library.aviso ? root.library.aviso : "")
            }

            Lbl {
                visible: root.info !== ""
                text: root.info
                bold: true
            }

            // ------------------------------------------------------------------------------------ Livros
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 0
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "A pasta da biblioteca guarda os seus livros (PDF), partituras de referência (MusicXML) e as suas obras. O Atelier lê tudo e cita a página ou os compassos quando usa.")
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    text: root.bridge && root.bridge.libraryFolder !== "" ? root.bridge.libraryFolder : qsTrc("atelier", "Nenhuma pasta escolhida ainda.")
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 4
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Escolher pasta")
                        view: root
                        nav: 1
                        onClicked: root.bridge.chooseLibraryFolder()
                    }

                    Btn {
                        visible: root.bridge && root.bridge.libraryFolder !== ""
                        text: qsTrc("atelier", "Tirar pasta")
                        view: root
                        nav: 2
                        onClicked: root.bridge.setLibraryFolder("")
                    }
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Ler a biblioteca agora")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.bridge.libraryFolder !== ""
                    view: root
                    nav: 3
                    onClicked: {
                        root.jobSummary = ""
                        root.notice = ""
                        root.bridge.startJob("/v1/library/index", {})
                    }
                }

                Lbl {
                    visible: root.bridge && root.bridge.toolBusy && root.bridge.libraryJob.rodando === true
                    text: root.bridge ? qsTrc("atelier", "Lendo: %1 de %2").arg(root.bridge.libraryJob.feito || 0).arg(root.bridge.libraryJob.total || 0) : ""
                    bold: true
                }

                Lbl {
                    visible: root.jobSummary !== ""
                    text: root.jobSummary
                    maximumLineCount: 10
                }

                Lbl {
                    visible: root.library !== null
                    text: root.library ? qsTrc("atelier", "Na biblioteca: %1 livro(s), %2 partitura(s), %3 obra(s) sua(s), %4 trechos.")
                                         .arg(root.library.contagem.livro).arg(root.library.contagem.partitura).arg(root.library.contagem.propria).arg(root.library.contagem.trechos) : ""
                    dim: true
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Mandar esta obra para a biblioteca")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.bridge.libraryFolder !== ""
                    view: root
                    nav: 4
                    onClicked: root.call("own", "POST", "/v1/library/own", { "work_id": root.bridge.workId, "title": root.bridge.workTitle() },
                                         { "busy": true, "label": qsTrc("atelier", "Guardando a obra na biblioteca"), "musicxml": true })
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: qsTrc("atelier", "Procurar nos livros")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Ex.: dobrar trompas com violas")
                    view: root
                    nav: 5
                    value: root.query
                    onValueChanged: root.query = value
                    onAccepted: searchButton.clicked(null)
                }

                Btn {
                    id: searchButton

                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Procurar")
                    enabled: root.bridge && root.bridge.connected && root.query.trim() !== ""
                    view: root
                    nav: 6
                    onClicked: root.runSearch()
                }

                Lbl {
                    visible: root.results !== null && root.results.length === 0
                    text: qsTrc("atelier", "Não achei nada sobre isso.")
                    dim: true
                }

                Repeater {
                    model: root.results ? root.results : []

                    delegate: ColumnLayout {
                        id: hit

                        required property var modelData

                        Layout.fillWidth: true
                        spacing: 2

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: hit.modelData.citacao
                            bold: true
                        }

                        Lbl {
                            text: hit.modelData.trecho
                            maximumLineCount: 6
                        }
                    }
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Repeater {
                    model: root.library ? root.library.fontes : []

                    delegate: ColumnLayout {
                        id: source

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 2

                        Lbl {
                            text: source.modelData.titulo
                            bold: true
                        }

                        Lbl {
                            text: root.sourceKind(source.modelData.tipo) + " · " + qsTrc("atelier", "%1 trechos").arg(source.modelData.trechos)
                                  + (source.modelData.aviso ? "\n" + source.modelData.aviso : "")
                            dim: true
                            maximumLineCount: 4
                        }

                        Btn {
                            text: qsTrc("atelier", "Tirar da biblioteca")
                            accessible.name: qsTrc("atelier", "Tirar da biblioteca: %1").arg(source.modelData.titulo)
                            view: root
                            nav: 10 + source.index
                            onClicked: root.call("sourceRemove", "DELETE", "/v1/library/sources/" + source.modelData.id, {}, {})
                        }
                    }
                }
            }

            // ------------------------------------------------------------------------------------ Guia
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 1
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "O guia resume o que os seus livros dizem sobre cada assunto, com a página de onde veio cada regra. O Atelier lê o guia em todo pedido. Só gasta dinheiro quando você manda gerar.")
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    visible: root.estimate !== null
                    text: root.estimate ? (root.estimate.usd !== null && root.estimate.usd !== undefined
                                           ? qsTrc("atelier", "Gerar todos os assuntos custa cerca de US$ %1.").arg(Number(root.estimate.usd).toFixed(2).replace(".", ","))
                                           : qsTrc("atelier", "Gerar todos os assuntos: custo desconhecido (o preço do modelo não está na tabela).")) : ""
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Gerar ou atualizar todos")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                    view: root
                    nav: 30
                    onClicked: {
                        root.jobSummary = ""
                        root.bridge.startJob("/v1/library/guide/generate", {})
                    }
                }

                Lbl {
                    visible: root.jobSummary !== ""
                    text: root.jobSummary
                    maximumLineCount: 10
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                GuideImport {
                    id: guideImport

                    bridge: root.bridge
                    navigationPanel: root.navigationPanel
                    navigationRowStart: root.navigationRowStart + 200
                    guides: root.guides

                    onImported: root.bridge.callTool("guide", "GET", "/v1/library/guide", {}, {})
                }

                Repeater {
                    model: root.guides

                    delegate: ColumnLayout {
                        id: guide

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: guide.modelData.nome
                            bold: true
                        }

                        Lbl {
                            text: guide.modelData.existe
                                  ? qsTrc("atelier", "%1 regras").arg(guide.modelData.regras) + (root.imported(guide.modelData) ? " · " + root.originText(guide.modelData.origem) : "")
                                    + (guide.modelData.editado ? qsTrc("atelier", " · editado por você") : "")
                                    + (guide.modelData.desatualizado ? qsTrc("atelier", " · os livros mudaram") : "")
                                  : qsTrc("atelier", "Ainda não gerado.")
                            dim: true
                            maximumLineCount: 3
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                text: guide.modelData.existe ? qsTrc("atelier", "Atualizar") : qsTrc("atelier", "Gerar")
                                enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                                accessible.name: qsTrc("atelier", "Gerar o guia de %1").arg(guide.modelData.nome)
                                view: root
                                nav: 31 + guide.index * 2
                                onClicked: root.generateGuide(guide.modelData, false)
                            }

                            Btn {
                                visible: guide.modelData.existe
                                text: qsTrc("atelier", "Ver e editar")
                                accessible.name: qsTrc("atelier", "Ver o guia de %1").arg(guide.modelData.nome)
                                view: root
                                nav: 32 + guide.index * 2
                                onClicked: root.call("guideRead", "GET", "/v1/library/guide/" + encodeURIComponent(guide.modelData.id), {}, {})
                            }

                            Btn {
                                visible: guide.modelData.existe
                                text: qsTrc("atelier", "Voltar à versão anterior")
                                accessible.name: qsTrc("atelier", "Voltar à versão anterior do guia de %1").arg(guide.modelData.nome)
                                view: root
                                nav: 150 + guide.index
                                onClicked: {
                                    root.restoreTopic = guide.modelData.id
                                    root.restoreVersion = null
                                    root.call("guideVersions", "GET", "/v1/guides/versions/" + encodeURIComponent(guide.modelData.id), {}, {})
                                }
                            }
                        }

                        // Gerar de novo um guia que veio do chat: confirma antes (a versão de agora fica guardada numa cópia)
                        Lbl {
                            visible: root.confirmGenerate === guide.modelData.id
                            text: qsTrc("atelier", "Este guia veio do chat. Gerar de novo troca as regras importadas pelas dos seus livros indexados (a versão de agora fica guardada). Gerar mesmo assim?")
                            bold: true
                            maximumLineCount: 6
                        }

                        Flow {
                            Layout.fillWidth: true
                            visible: root.confirmGenerate === guide.modelData.id
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Gerar mesmo assim")
                                accentButton: true
                                enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                                view: root
                                nav: 170 + guide.index
                                onClicked: root.generateGuide(guide.modelData, true)
                            }

                            Btn {
                                text: qsTrc("atelier", "Não")
                                view: root
                                nav: 170 + guide.index
                                onClicked: root.confirmGenerate = ""
                            }
                        }

                        Lbl {
                            visible: root.restoreTopic === guide.modelData.id && root.restoreVersion !== null
                            text: root.restoreVersion ? qsTrc("atelier", "Voltar à versão de %1 (%2 regras)? A de agora fica guardada.").arg(String(root.restoreVersion.em).replace("T", " ").substring(0, 16)).arg(root.restoreVersion.regras) : ""
                            bold: true
                            maximumLineCount: 4
                        }

                        Flow {
                            Layout.fillWidth: true
                            visible: root.restoreTopic === guide.modelData.id && root.restoreVersion !== null
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Voltar")
                                accentButton: true
                                view: root
                                nav: 190 + guide.index
                                onClicked: root.call("guideRestore", "POST", "/v1/guides/restore/" + encodeURIComponent(guide.modelData.id), { "arquivo": root.restoreVersion.arquivo }, {})
                            }

                            Btn {
                                text: qsTrc("atelier", "Não")
                                view: root
                                nav: 190 + guide.index
                                onClicked: {
                                    root.restoreTopic = ""
                                    root.restoreVersion = null
                                }
                            }
                        }
                    }
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.guideOpen
                    spacing: 6

                    SeparatorLine {
                        Layout.fillWidth: true
                    }

                    Lbl {
                        text: qsTrc("atelier", "Guia: %1").arg(root.guideName)
                        bold: true
                    }

                    TextInputArea {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 200

                        currentText: root.guideText
                        navigation.panel: root.navigationPanel
                        navigation.row: root.navigationRowStart + 60

                        onTextChanged: function(newTextValue) {
                            root.guideText = newTextValue
                        }
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Btn {
                            text: qsTrc("atelier", "Salvar")
                            accentButton: true
                            view: root
                            nav: 61
                            onClicked: root.call("guideSave", "PUT", "/v1/library/guide/" + encodeURIComponent(root.guideId), { "texto": root.guideText }, {})
                        }

                        Btn {
                            text: qsTrc("atelier", "Apagar o guia")
                            view: root
                            nav: 62
                            onClicked: root.call("guideDelete", "DELETE", "/v1/library/guide/" + encodeURIComponent(root.guideId), {}, {})
                        }

                        Btn {
                            text: qsTrc("atelier", "Fechar")
                            view: root
                            nav: 63
                            onClicked: root.guideOpen = false
                        }
                    }
                }
            }

            // ------------------------------------------------------------------------------------ Regras
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 2
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Regras são avisos que o Atelier confere na partitura (por exemplo, \"trompetes não passam do Sol5\"). Uma regra sugerida só vale depois que você aprova.")
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    text: qsTrc("atelier", "Sugerir regras dos livros")
                    bold: true
                }

                StyledDropdown {
                    id: topicPicker

                    Layout.fillWidth: true

                    model: root.guideModel()
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 80

                    onActivated: function(index, value) {
                        topicPicker.currentIndex = index
                        root.suggestTopic = value
                    }
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Sugerir regras")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.suggestTopic !== ""
                    view: root
                    nav: 81
                    onClicked: root.call("ruleSuggest", "POST", "/v1/library/rules/suggest", { "assunto": root.suggestTopic },
                                         { "busy": true, "label": qsTrc("atelier", "Procurando regras nos livros") })
                }

                Lbl {
                    text: qsTrc("atelier", "Escrever uma regra")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Ex.: trompetes não passam do Sol5")
                    view: root
                    nav: 82
                    value: root.ruleText
                    onValueChanged: {
                        root.ruleText = value
                        root.interpretation = null
                    }
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Entender a regra")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.ruleText.trim() !== ""
                    view: root
                    nav: 83
                    onClicked: root.call("ruleInterpret", "POST", "/v1/library/rules/interpret", { "texto": root.ruleText },
                                         { "busy": true, "label": qsTrc("atelier", "Entendendo a regra") })
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    visible: root.interpretation !== null
                    spacing: 4

                    Lbl {
                        text: root.interpretation ? (root.interpretation.verificacao ? qsTrc("atelier", "O Atelier vai conferir assim: %1").arg(root.interpretation.descricao) : "") + (root.interpretation.nota ? "\n" + root.interpretation.nota : "") : ""
                        maximumLineCount: 8
                    }

                    Btn {
                        Layout.fillWidth: true

                        text: qsTrc("atelier", "Guardar a regra")
                        accentButton: true
                        view: root
                        nav: 84
                        onClicked: root.call("ruleCreate", "POST", "/v1/library/rules",
                                             { "texto": root.ruleText, "perfil": root.bridge.profile !== "" ? root.bridge.profile : "orquestra", "verificacao": root.interpretation.verificacao },
                                             {})
                    }
                }

                // As três listas: sugeridas, aprovadas, recusadas
                Repeater {
                    model: [
                        { "state": "sugerida", "title": qsTrc("atelier", "Sugeridas") },
                        { "state": "aprovada", "title": qsTrc("atelier", "Valendo") }
                    ]

                    delegate: ColumnLayout {
                        id: ruleGroup

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 6

                        Lbl {
                            visible: root.rulesBy(ruleGroup.modelData.state).length > 0
                            text: ruleGroup.modelData.title + " (" + root.rulesBy(ruleGroup.modelData.state).length + ")"
                            bold: true
                        }

                        Repeater {
                            model: root.rulesBy(ruleGroup.modelData.state)

                            delegate: ColumnLayout {
                                id: rule

                                required property var modelData
                                required property int index

                                Layout.fillWidth: true
                                spacing: 4

                                SeparatorLine {
                                    Layout.fillWidth: true
                                }

                                Lbl {
                                    text: rule.modelData.texto
                                    maximumLineCount: 6
                                }

                                Lbl {
                                    visible: rule.modelData.citacao !== null && rule.modelData.citacao !== ""
                                    text: qsTrc("atelier", "Fonte: %1").arg(rule.modelData.citacao)
                                    dim: true
                                    maximumLineCount: 3
                                }

                                Lbl {
                                    text: rule.modelData.mecanica ? qsTrc("atelier", "Confere sozinho: %1").arg(rule.modelData.descricao) : qsTrc("atelier", "Só lembrete para a IA.")
                                    dim: true
                                    maximumLineCount: 3
                                }

                                ColumnLayout {
                                    Layout.fillWidth: true
                                    visible: root.editingRule === rule.modelData.id
                                    spacing: 4

                                    TextBox {
                                        hint: qsTrc("atelier", "A regra")
                                        view: root
                                        nav: 300 + ruleGroup.index * 100 + rule.index * 3
                                        value: root.editRuleText
                                        onValueChanged: root.editRuleText = value
                                    }

                                    Flow {
                                        Layout.fillWidth: true
                                        spacing: 6

                                        Btn {
                                            text: qsTrc("atelier", "Salvar")
                                            accentButton: true
                                            view: root
                                            nav: 301 + ruleGroup.index * 100 + rule.index * 3
                                            onClicked: root.call("ruleAct", "PUT", "/v1/library/rules/" + encodeURIComponent(rule.modelData.id), { "texto": root.editRuleText }, {})
                                        }

                                        Btn {
                                            text: qsTrc("atelier", "Cancelar")
                                            view: root
                                            nav: 302 + ruleGroup.index * 100 + rule.index * 3
                                            onClicked: root.editingRule = ""
                                        }
                                    }
                                }

                                Flow {
                                    Layout.fillWidth: true
                                    spacing: 6
                                    visible: root.editingRule !== rule.modelData.id

                                    Btn {
                                        visible: ruleGroup.modelData.state === "sugerida"
                                        text: qsTrc("atelier", "Aprovar")
                                        accentButton: true
                                        accessible.name: qsTrc("atelier", "Aprovar a regra: %1").arg(rule.modelData.texto)
                                        view: root
                                        nav: 301 + ruleGroup.index * 100 + rule.index * 3
                                        onClicked: root.call("ruleAct", "POST", "/v1/library/rules/" + encodeURIComponent(rule.modelData.id) + "/approve", {}, {})
                                    }

                                    Btn {
                                        text: ruleGroup.modelData.state === "sugerida" ? qsTrc("atelier", "Recusar") : qsTrc("atelier", "Desligar")
                                        accessible.name: qsTrc("atelier", "Recusar a regra: %1").arg(rule.modelData.texto)
                                        view: root
                                        nav: 302 + ruleGroup.index * 100 + rule.index * 3
                                        onClicked: root.call("ruleAct", "POST", "/v1/library/rules/" + encodeURIComponent(rule.modelData.id) + "/reject", {}, {})
                                    }

                                    Btn {
                                        text: qsTrc("atelier", "Editar")
                                        accessible.name: qsTrc("atelier", "Editar a regra: %1").arg(rule.modelData.texto)
                                        view: root
                                        nav: 300 + ruleGroup.index * 100 + rule.index * 3
                                        onClicked: {
                                            root.editRuleText = rule.modelData.texto
                                            root.editingRule = rule.modelData.id
                                        }
                                    }

                                    Btn {
                                        visible: ruleGroup.modelData.state === "aprovada"
                                        text: qsTrc("atelier", "Apagar")
                                        accessible.name: qsTrc("atelier", "Apagar a regra: %1").arg(rule.modelData.texto)
                                        view: root
                                        nav: 303 + ruleGroup.index * 100 + rule.index * 3
                                        onClicked: root.call("ruleAct", "DELETE", "/v1/library/rules/" + encodeURIComponent(rule.modelData.id), {}, {})
                                    }
                                }
                            }
                        }
                    }
                }

                Btn {
                    visible: root.rulesBy("recusada").length > 0
                    text: root.showRejected ? qsTrc("atelier", "Esconder as recusadas") : qsTrc("atelier", "Mostrar as recusadas (%1)").arg(root.rulesBy("recusada").length)
                    view: root
                    nav: 85
                    onClicked: root.showRejected = !root.showRejected
                }

                Repeater {
                    model: root.showRejected ? root.rulesBy("recusada") : []

                    delegate: ColumnLayout {
                        id: rejected

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: rejected.modelData.texto
                            dim: true
                            maximumLineCount: 4
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Aprovar")
                                view: root
                                nav: 700 + rejected.index * 2
                                onClicked: root.call("ruleAct", "POST", "/v1/library/rules/" + encodeURIComponent(rejected.modelData.id) + "/approve", {}, {})
                            }

                            Btn {
                                text: qsTrc("atelier", "Apagar")
                                view: root
                                nav: 701 + rejected.index * 2
                                onClicked: root.call("ruleAct", "DELETE", "/v1/library/rules/" + encodeURIComponent(rejected.modelData.id), {}, {})
                            }
                        }
                    }
                }

                Lbl {
                    visible: root.rules.length === 0
                    text: qsTrc("atelier", "Nenhuma regra ainda.")
                    dim: true
                }
            }

            // ------------------------------------------------------------------------------------ Meu gosto
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 3
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "O Atelier aprende o seu gosto com o que você muda depois de aceitar uma sugestão. Você vê, corrige ou apaga tudo aqui; o que está ligado entra em todo pedido.")
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    visible: root.taste !== null
                    text: root.taste ? qsTrc("atelier", "Olhei %1 sugestões suas, de %2 obra(s).").arg(root.taste.analisados.pares).arg(root.taste.analisados.obras) : ""
                    dim: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Atualizar")
                        enabled: root.bridge && root.bridge.connected
                        view: root
                        nav: 100
                        onClicked: root.call("tasteAct", "POST", "/v1/taste/refresh", {}, {})
                    }

                    Btn {
                        text: qsTrc("atelier", "Resumir com a IA")
                        enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                        view: root
                        nav: 101
                        onClicked: root.call("tasteSummarize", "POST", "/v1/taste/summarize", {}, { "busy": true, "label": qsTrc("atelier", "Resumindo o seu gosto") })
                    }
                }

                Repeater {
                    model: root.taste ? root.taste.itens : []

                    delegate: ColumnLayout {
                        id: item

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: item.modelData.texto
                            opacity: item.modelData.ativo ? 1 : 0.5
                            maximumLineCount: 6
                        }

                        Lbl {
                            text: (item.modelData.origem === "manual" ? qsTrc("atelier", "Escrito por você") : (item.modelData.origem === "ia" ? qsTrc("atelier", "Resumo da IA") : qsTrc("atelier", "Calculado dos seus ajustes")))
                                  + (item.modelData.ativo ? "" : qsTrc("atelier", " · desligado"))
                            dim: true
                        }

                        ColumnLayout {
                            Layout.fillWidth: true
                            visible: root.editingItem === item.modelData.id
                            spacing: 4

                            TextBox {
                                hint: qsTrc("atelier", "O que o Atelier deve lembrar")
                                view: root
                                nav: 500 + item.index * 4
                                value: root.editItemText
                                onValueChanged: root.editItemText = value
                            }

                            Flow {
                                Layout.fillWidth: true
                                spacing: 6

                                Btn {
                                    text: qsTrc("atelier", "Salvar")
                                    accentButton: true
                                    view: root
                                    nav: 501 + item.index * 4
                                    onClicked: root.call("tasteAct", "PUT", "/v1/taste/items/" + encodeURIComponent(item.modelData.id), { "texto": root.editItemText }, {})
                                }

                                Btn {
                                    text: qsTrc("atelier", "Cancelar")
                                    view: root
                                    nav: 502 + item.index * 4
                                    onClicked: root.editingItem = ""
                                }
                            }
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6
                            visible: root.editingItem !== item.modelData.id

                            Btn {
                                text: item.modelData.ativo ? qsTrc("atelier", "Desligar") : qsTrc("atelier", "Ligar")
                                accessible.name: qsTrc("atelier", "Ligar ou desligar: %1").arg(item.modelData.texto)
                                view: root
                                nav: 500 + item.index * 4
                                onClicked: root.call("tasteAct", "PUT", "/v1/taste/items/" + encodeURIComponent(item.modelData.id), { "ativo": !item.modelData.ativo }, {})
                            }

                            Btn {
                                text: qsTrc("atelier", "Editar")
                                accessible.name: qsTrc("atelier", "Editar: %1").arg(item.modelData.texto)
                                view: root
                                nav: 501 + item.index * 4
                                onClicked: {
                                    root.editItemText = item.modelData.texto
                                    root.editingItem = item.modelData.id
                                }
                            }

                            Btn {
                                text: qsTrc("atelier", "Apagar")
                                accessible.name: qsTrc("atelier", "Apagar: %1").arg(item.modelData.texto)
                                view: root
                                nav: 503 + item.index * 4
                                onClicked: root.call("tasteAct", "DELETE", "/v1/taste/items/" + encodeURIComponent(item.modelData.id), {}, {})
                            }
                        }
                    }
                }

                Lbl {
                    visible: root.taste !== null && root.taste.itens.length === 0
                    text: qsTrc("atelier", "Ainda não aprendi nada: preciso de pelo menos %1 sugestões aceitas e ajustadas por você.").arg(root.taste ? root.taste.minimo_de_casos : 3)
                    dim: true
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: qsTrc("atelier", "Acrescentar uma preferência")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Ex.: prefiro violas dobrando a melodia")
                    view: root
                    nav: 102
                    value: root.tasteText
                    onValueChanged: root.tasteText = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Acrescentar")
                    enabled: root.bridge && root.bridge.connected && root.tasteText.trim() !== ""
                    view: root
                    nav: 103
                    onClicked: root.call("tasteAct", "POST", "/v1/taste/items", { "texto": root.tasteText }, {})
                }
            }
        }
    }
}
