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

// Aba "Reaper": exporta a partitura para um projeto do Reaper (com marcadores de cena e vídeo, ou com o jeito da big band).
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 4000

    property int section: 0
    readonly property var sectionNames: [qsTrc("atelier", "Exportar"), qsTrc("atelier", "Cinema"), qsTrc("atelier", "Big band")]
    property string notice: ""
    property string info: ""

    // Exportar
    property string destination: ""
    property string projectName: ""
    property var result: null

    // Big band
    property string swing: ""
    property string drumMap: ""

    // Cinema
    property var scene: null
    property bool sceneLoaded: false
    property string video: ""
    property string startTime: "00:00:00:00"
    property real fps: 24
    property bool dropFrame: false
    property string pointTime: ""
    property string pointLabel: ""
    property string pointPriority: "media"
    property string pointEnd: ""
    property string pointMeasure: ""
    property string editingPoint: ""
    property string minTempo: "60"
    property string maxTempo: "180"
    property var suggestions: []
    property bool anchor: false

    readonly property bool bigband: root.bridge && root.bridge.profile === "bigband"

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.info = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    function chooseDestination() {
        const path = root.bridge.chooseFolder(qsTrc("atelier", "Escolha a pasta do projeto do Reaper"))
        if (path !== "") {
            root.destination = path
        }
    }

    function exportBody() {
        const body = { "destino": root.destination, "nome": root.projectName }
        return body
    }

    function exportReaper() {
        root.result = null
        const body = root.exportBody()
        let path = "/v1/reaper"
        if (root.bigband) {
            path = "/v1/bigband/reaper"
            Object.assign(body, root.bigbandBody())
        }
        root.call("reaperExport", "POST", path, body, { "busy": true, "label": qsTrc("atelier", "Montando o projeto do Reaper"), "musicxml": true })
    }

    function bigbandBody() {
        const body = {}
        if (root.toNumber(root.swing) !== null) {
            body.swing = root.toNumber(root.swing)
        }
        if (root.drumMap !== "") {
            body.mapa_bateria = root.drumMap
        }
        return body
    }

    function exportBigband() {
        root.result = null
        const body = Object.assign(root.exportBody(), root.bigbandBody())
        root.call("reaperExport", "POST", "/v1/bigband/reaper", body, { "busy": true, "label": qsTrc("atelier", "Montando o projeto de big band"), "musicxml": true })
    }

    // ---- cinema
    function loadScene() {
        if (root.bridge.workId !== "") {
            root.bridge.callTool("scene", "GET", "/v1/cinema/pontos?work=" + encodeURIComponent(root.bridge.workId), {}, {})
        }
    }

    function pointsBody(points) {
        const list = []
        for (let i = 0; i < points.length; ++i) {
            const p = points[i]
            const item = { "tempo": p.tempo, "rotulo": p.rotulo, "prioridade": p.prioridade }
            if (p.id) {
                item.id = p.id
            }
            if (p.fim) {
                item.fim = p.fim
            }
            if (p.compasso) {
                item.compasso = p.compasso
                item.tempo_no_compasso = p.tempo_no_compasso || 1
            }
            list.push(item)
        }
        return { "work": root.bridge.workId, "fps": root.fps, "drop_frame": root.dropFrame, "inicio": root.startTime, "video": root.video, "pontos": list }
    }

    function saveScene(points) {
        root.call("sceneSave", "PUT", "/v1/cinema/pontos", root.pointsBody(points), {})
    }

    function currentPoints() {
        return root.scene ? root.scene.pontos : []
    }

    function clearForm() {
        root.pointTime = ""
        root.pointLabel = ""
        root.pointPriority = "media"
        root.pointEnd = ""
        root.pointMeasure = ""
        root.editingPoint = ""
    }

    function savePoint() {
        const points = root.currentPoints().slice()
        const point = { "tempo": root.pointTime, "rotulo": root.pointLabel, "prioridade": root.pointPriority, "fim": root.pointEnd,
                        "compasso": root.pointMeasure !== "" ? parseInt(root.pointMeasure) : null, "tempo_no_compasso": 1 }
        if (root.editingPoint !== "") {
            for (let i = 0; i < points.length; ++i) {
                if (points[i].id === root.editingPoint) {
                    point.id = root.editingPoint
                    point.tempo_no_compasso = points[i].tempo_no_compasso || 1
                    points[i] = point
                }
            }
        } else {
            points.push(point)
        }
        root.saveScene(points)
    }

    function editPoint(p) {
        root.pointTime = p.tempo
        root.pointLabel = p.rotulo
        root.pointPriority = p.prioridade
        root.pointEnd = p.fim ? p.fim : ""
        root.pointMeasure = p.compasso ? String(p.compasso) : ""
        root.editingPoint = p.id
    }

    function deletePoint(id) {
        const points = []
        const all = root.currentPoints()
        for (let i = 0; i < all.length; ++i) {
            if (all[i].id !== id) {
                points.push(all[i])
            }
        }
        root.saveScene(points)
    }

    // Um número escrito com vírgula ou ponto ("2,5"); vazio ou inválido = não informado (null)
    function toNumber(text) {
        const value = parseFloat(String(text).trim().replace(",", "."))
        return isNaN(value) ? null : value
    }

    function suggestTempo() {
        const limits = { "compasso": "4/4" }
        const low = root.toNumber(root.minTempo)
        const high = root.toNumber(root.maxTempo)
        if (low !== null) {
            limits.bpm_min = low
        }
        if (high !== null) {
            limits.bpm_max = high
        }
        root.suggestions = []
        root.call("tempoMap", "POST", "/v1/cinema/andamento", { "work": root.bridge.workId, "limites": limits },
                  { "busy": true, "label": qsTrc("atelier", "Procurando o andamento"), "timeout": 60000 })
    }

    function useSuggestion(index) {
        // Os pontos passam a ter o compasso e o tempo em que caem; com "ancorar", o Reaper refaz o andamento para eles caírem no segundo certo
        const hits = root.suggestions[index].acertos
        const points = []
        const all = root.currentPoints()
        for (let i = 0; i < all.length; ++i) {
            const p = Object.assign({}, all[i])
            for (let j = 0; j < hits.length; ++j) {
                if (hits[j].id === p.id) {
                    p.compasso = hits[j].compasso
                    p.tempo_no_compasso = hits[j].tempo
                }
            }
            points.push(p)
        }
        root.anchor = true
        root.saveScene(points)
    }

    function exportCinema() {
        root.result = null
        const body = Object.assign({ "work": root.bridge.workId, "ancorar": root.anchor }, root.exportBody())
        root.call("reaperExport", "POST", "/v1/cinema/reaper", body, { "busy": true, "label": qsTrc("atelier", "Montando o projeto com os marcadores"), "musicxml": true })
    }

    function fpsModel() {
        const values = [23.976, 24, 25, 29.97, 30, 48, 50, 59.94, 60]
        const list = []
        for (let i = 0; i < values.length; ++i) {
            list.push({ "text": String(values[i]).replace(".", ",") + qsTrc("atelier", " quadros por segundo"), "value": values[i] })
        }
        return list
    }

    function priorityText(p) {
        return p === "alta" ? qsTrc("atelier", "alta") : (p === "baixa" ? qsTrc("atelier", "baixa") : qsTrc("atelier", "média"))
    }

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.loadScene()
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

        function onWorkIdChanged() {
            root.scene = null
            root.sceneLoaded = false
            if (root.visible) {
                root.loadScene()
            }
        }

        function onToolFinished(key, ok, data, message) {
            if (key === "reaperExport") {
                root.notice = ok ? "" : message
                root.result = ok ? data : null
                if (ok) {
                    root.bridge.openFolder(data.caminho)   // abre a pasta do projeto, com o arquivo selecionado
                }
            } else if (key === "scene" || key === "sceneSave") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.scene = data
                    root.sceneLoaded = true
                    root.fps = data.fps
                    root.dropFrame = data.drop_frame
                    root.startTime = data.inicio
                    root.video = data.video ? data.video : ""
                    if (key === "sceneSave") {
                        root.clearForm()
                    }
                }
            } else if (key === "tempoMap") {
                root.notice = ok ? "" : message
                root.suggestions = ok ? data.sugestoes : []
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

            // ------------------------------------------------------------------------------------ resultado (vale para as três partes)
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.result !== null
                spacing: 4

                Lbl {
                    text: root.result ? qsTrc("atelier", "Projeto gravado em: %1").arg(root.result.caminho) : ""
                    bold: true
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 4
                }

                Lbl {
                    text: root.result ? qsTrc("atelier", "%1 faixa(s).").arg(root.result.faixas) + (root.result.avisos && root.result.avisos.length > 0 ? "\n" + root.result.avisos.join("\n") : "") : ""
                    maximumLineCount: 8
                }

                Btn {
                    text: qsTrc("atelier", "Abrir a pasta")
                    view: root
                    nav: 90
                    onClicked: root.bridge.openFolder(root.result.caminho)
                }
            }

            // ------------------------------------------------------------------------------------ Exportar
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 0
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Leva a partitura inteira para o Reaper: uma faixa por instrumento, já com a dinâmica, o andamento e os sons provisórios. Depois é só trocar pelos seus sons.")
                    dim: true
                    maximumLineCount: 6
                }

                Lbl {
                    text: root.bigband ? qsTrc("atelier", "Tipo da obra: Big band (pastas por seção, swing e bateria). Para mudar, use a aba Caderno.")
                                       : qsTrc("atelier", "Tipo da obra: Orquestra (naipes). Para mudar, use a aba Caderno.")
                    bold: true
                    maximumLineCount: 4
                }

                Lbl {
                    text: qsTrc("atelier", "Pasta do projeto")
                    bold: true
                }

                Lbl {
                    text: root.destination !== "" ? root.destination : qsTrc("atelier", "A pasta de dados do Atelier (Reaper).")
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 4
                    dim: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Escolher pasta")
                        view: root
                        nav: 1
                        onClicked: root.chooseDestination()
                    }

                    Btn {
                        visible: root.destination !== ""
                        text: qsTrc("atelier", "Pasta padrão")
                        view: root
                        nav: 2
                        onClicked: root.destination = ""
                    }
                }

                TextBox {
                    hint: qsTrc("atelier", "Nome do projeto (opcional)")
                    view: root
                    nav: 3
                    value: root.projectName
                    onValueChanged: root.projectName = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Exportar para o Reaper")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                    view: root
                    nav: 4
                    onClicked: root.exportReaper()
                }

                Lbl {
                    text: qsTrc("atelier", "Quando o projeto fica pronto, a pasta dele abre sozinha.")
                    dim: true
                }
            }

            // ------------------------------------------------------------------------------------ Cinema
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 1
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "Para música de filme: marque os pontos da cena (um corte, uma entrada), peça o andamento que faz a música cair neles e exporte com os marcadores e o vídeo.")
                    dim: true
                    maximumLineCount: 6
                }

                StyledDropdown {
                    id: fpsPicker

                    Layout.fillWidth: true

                    model: root.fpsModel()
                    currentIndex: 1

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 10

                    onActivated: function(index, value) {
                        fpsPicker.currentIndex = index
                        root.fps = value
                    }
                }

                CheckBox {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Contagem com quadros descartados (drop frame): só para vídeo de 29,97 ou 59,94 quadros; na dúvida, deixe desligado")
                    checked: root.dropFrame
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 11
                    onClicked: root.dropFrame = !root.dropFrame
                }

                TextBox {
                    hint: qsTrc("atelier", "Onde a música começa no vídeo (hh:mm:ss:qq)")
                    view: root
                    nav: 12
                    value: root.startTime
                    onValueChanged: root.startTime = value
                }

                Lbl {
                    text: root.video !== "" ? root.video : qsTrc("atelier", "Nenhum vídeo escolhido (é opcional).")
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 4
                    dim: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Escolher o vídeo")
                        view: root
                        nav: 13
                        onClicked: {
                            const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha o vídeo da cena"), [qsTrc("atelier", "Vídeo (*.mp4 *.mov *.mkv *.avi *.m4v)")])
                            if (path !== "") {
                                root.video = path
                            }
                        }
                    }

                    Btn {
                        visible: root.video !== ""
                        text: qsTrc("atelier", "Tirar o vídeo")
                        view: root
                        nav: 14
                        onClicked: root.video = ""
                    }

                    Btn {
                        text: qsTrc("atelier", "Guardar a cena")
                        enabled: root.bridge && root.bridge.workId !== ""
                        view: root
                        nav: 15
                        onClicked: root.saveScene(root.currentPoints())
                    }
                }

                Lbl {
                    text: qsTrc("atelier", "Pontos da cena")
                    bold: true
                }

                Repeater {
                    model: root.scene ? root.scene.pontos : []

                    delegate: ColumnLayout {
                        id: point

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: point.modelData.tempo + " · " + point.modelData.rotulo
                            bold: true
                        }

                        Lbl {
                            text: qsTrc("atelier", "prioridade %1").arg(root.priorityText(point.modelData.prioridade))
                                  + (point.modelData.fim ? qsTrc("atelier", " · vai até %1").arg(point.modelData.fim) : "")
                                  + (point.modelData.compasso ? qsTrc("atelier", " · compasso %1").arg(point.modelData.compasso) : "")
                            dim: true
                            maximumLineCount: 3
                        }

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Btn {
                                text: qsTrc("atelier", "Editar")
                                accessible.name: qsTrc("atelier", "Editar o ponto: %1").arg(point.modelData.rotulo)
                                view: root
                                nav: 20 + point.index * 2
                                onClicked: root.editPoint(point.modelData)
                            }

                            Btn {
                                text: qsTrc("atelier", "Apagar")
                                accessible.name: qsTrc("atelier", "Apagar o ponto: %1").arg(point.modelData.rotulo)
                                view: root
                                nav: 21 + point.index * 2
                                onClicked: root.deletePoint(point.modelData.id)
                            }
                        }
                    }
                }

                Lbl {
                    visible: root.scene !== null && root.scene.pontos.length === 0
                    text: qsTrc("atelier", "Nenhum ponto ainda. Acrescente um abaixo.")
                    dim: true
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: root.editingPoint !== "" ? qsTrc("atelier", "Mudar o ponto") : qsTrc("atelier", "Novo ponto")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Tempo do vídeo (hh:mm:ss:qq), ex.: 00:00:12:00")
                    view: root
                    nav: 200
                    value: root.pointTime
                    onValueChanged: root.pointTime = value
                }

                TextBox {
                    hint: qsTrc("atelier", "O que acontece (ex.: corte para a rua)")
                    view: root
                    nav: 201
                    value: root.pointLabel
                    onValueChanged: root.pointLabel = value
                }

                StyledDropdown {
                    id: priorityPicker

                    Layout.fillWidth: true

                    model: [{ "text": qsTrc("atelier", "Prioridade alta"), "value": "alta" }, { "text": qsTrc("atelier", "Prioridade média"), "value": "media" }, { "text": qsTrc("atelier", "Prioridade baixa"), "value": "baixa" }]
                    currentIndex: root.pointPriority === "alta" ? 0 : (root.pointPriority === "baixa" ? 2 : 1)

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 202

                    onActivated: function(index, value) {
                        root.pointPriority = value
                    }
                }

                TextBox {
                    hint: qsTrc("atelier", "Até quando, em hh:mm:ss:qq (opcional)")
                    view: root
                    nav: 203
                    value: root.pointEnd
                    onValueChanged: root.pointEnd = value
                }

                TextBox {
                    hint: qsTrc("atelier", "Compasso onde cai (opcional)")
                    view: root
                    nav: 204
                    value: root.pointMeasure
                    onValueChanged: root.pointMeasure = value
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: root.editingPoint !== "" ? qsTrc("atelier", "Salvar o ponto") : qsTrc("atelier", "Acrescentar o ponto")
                        accentButton: true
                        enabled: root.bridge && root.bridge.workId !== "" && root.pointTime !== ""
                        view: root
                        nav: 205
                        onClicked: root.savePoint()
                    }

                    Btn {
                        visible: root.editingPoint !== ""
                        text: qsTrc("atelier", "Cancelar")
                        view: root
                        nav: 206
                        onClicked: root.clearForm()
                    }
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                Lbl {
                    text: qsTrc("atelier", "Sugerir o andamento")
                    bold: true
                }

                TextBox {
                    hint: qsTrc("atelier", "Andamento mínimo (por minuto)")
                    view: root
                    nav: 210
                    value: root.minTempo
                    onValueChanged: root.minTempo = value
                }

                TextBox {
                    hint: qsTrc("atelier", "Andamento máximo (por minuto)")
                    view: root
                    nav: 211
                    value: root.maxTempo
                    onValueChanged: root.maxTempo = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Sugerir o andamento")
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.scene !== null && root.scene.pontos.length > 0
                    view: root
                    nav: 212
                    onClicked: root.suggestTempo()
                }

                Repeater {
                    model: root.suggestions

                    delegate: ColumnLayout {
                        id: suggestion

                        required property var modelData
                        required property int index

                        Layout.fillWidth: true
                        spacing: 4

                        SeparatorLine {
                            Layout.fillWidth: true
                        }

                        Lbl {
                            text: suggestion.modelData.titulo
                            bold: true
                        }

                        Lbl {
                            text: suggestion.modelData.resumo
                            maximumLineCount: 6
                        }

                        Lbl {
                            text: suggestion.modelData.explicacao ? suggestion.modelData.explicacao.join("\n") : ""
                            dim: true
                            maximumLineCount: 8
                        }

                        Lbl {
                            visible: suggestion.modelData.avisos && suggestion.modelData.avisos.length > 0
                            text: suggestion.modelData.avisos ? suggestion.modelData.avisos.join("\n") : ""
                            maximumLineCount: 6
                        }

                        Btn {
                            text: qsTrc("atelier", "Usar esta sugestão")
                            accessible.name: qsTrc("atelier", "Usar a sugestão de andamento: %1").arg(suggestion.modelData.titulo)
                            view: root
                            nav: 220 + suggestion.index
                            onClicked: root.useSuggestion(suggestion.index)
                        }
                    }
                }

                SeparatorLine {
                    Layout.fillWidth: true
                }

                CheckBox {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Refazer o andamento para os pontos caírem no segundo certo")
                    checked: root.anchor
                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 230
                    onClicked: root.anchor = !root.anchor
                }

                TextBox {
                    hint: qsTrc("atelier", "Nome do projeto (opcional)")
                    view: root
                    nav: 231
                    value: root.projectName
                    onValueChanged: root.projectName = value
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Exportar com os marcadores")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy && root.bridge.workId !== ""
                    view: root
                    nav: 232
                    onClicked: root.exportCinema()
                }
            }

            // ------------------------------------------------------------------------------------ Big band
            ColumnLayout {
                Layout.fillWidth: true
                visible: root.section === 2
                spacing: 8

                Lbl {
                    text: qsTrc("atelier", "A big band vai para o Reaper com as pastas por seção (saxes, trompetes, trombones, ritmo), o swing e a bateria.")
                    dim: true
                    maximumLineCount: 5
                }

                Lbl {
                    text: root.bigband ? qsTrc("atelier", "Esta obra está como Big band.") : qsTrc("atelier", "Esta obra está como Orquestra.")
                    bold: true
                }

                Btn {
                    text: root.bigband ? qsTrc("atelier", "Voltar para Orquestra") : qsTrc("atelier", "Marcar esta obra como Big band")
                    enabled: root.bridge && root.bridge.workId !== ""
                    view: root
                    nav: 40
                    onClicked: root.bridge.setProfile(root.bigband ? "orquestra" : "bigband")
                }

                Lbl {
                    text: qsTrc("atelier", "Swing")
                    bold: true
                }

                StyledDropdown {
                    id: swingPicker

                    Layout.fillWidth: true

                    model: [{ "text": qsTrc("atelier", "O do perfil (big band: tercina)"), "value": "" }, { "text": qsTrc("atelier", "Reto (1)"), "value": "1" },
                        { "text": qsTrc("atelier", "Leve (1,5)"), "value": "1.5" }, { "text": qsTrc("atelier", "Tercina (2)"), "value": "2" }, { "text": qsTrc("atelier", "Arrastado (3)"), "value": "3" }]
                    currentIndex: 0

                    navigation.panel: root.navigationPanel
                    navigation.row: root.navigationRowStart + 41

                    onActivated: function(index, value) {
                        swingPicker.currentIndex = index
                        root.swing = value
                    }
                }

                Lbl {
                    text: qsTrc("atelier", "Bateria")
                    bold: true
                }

                Lbl {
                    text: root.drumMap !== "" ? root.drumMap : qsTrc("atelier", "Bateria padrão (as notas como estão)")
                    wrapMode: Text.WrapAnywhere
                    maximumLineCount: 3
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6

                    Btn {
                        text: qsTrc("atelier", "Escolher o mapa da bateria")
                        view: root
                        nav: 42
                        onClicked: {
                            const path = root.bridge.chooseFile(qsTrc("atelier", "Escolha o mapa da bateria (modelo: bateria.json)"), [qsTrc("atelier", "Mapa da bateria (*.json)")])
                            if (path !== "") {
                                root.drumMap = path
                            }
                        }
                    }

                    Btn {
                        visible: root.drumMap !== ""
                        text: qsTrc("atelier", "Usar a bateria padrão")
                        view: root
                        nav: 43
                        onClicked: root.drumMap = ""
                    }
                }

                Btn {
                    Layout.fillWidth: true

                    text: qsTrc("atelier", "Exportar como big band")
                    accentButton: true
                    enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                    view: root
                    nav: 44
                    onClicked: root.exportBigband()
                }
            }
        }
    }
}
