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
import MuseScore.Atelier

Item {
    id: root

    property NavigationSection navigationSection: null
    property int navigationOrderStart: 0

    AtelierBridge {
        id: atelierBridge
    }

    // Só para o teste automático (ver fork/LEIA-ME.md): abre numa aba e/ou com o painel mais estreito.
    // A aba aberta: a posição dela no StackLayout (0 Conversa, 1 Formação, 2 Caderno, 3 Ideias, 4 Versões e Backups, 5 Compor,
    // 6 Biblioteca, 7 Voz, 8 Reaper). Lembrada entre uma sessão e outra, junto com a parte de cada aba.
    property int currentTab: 0
    readonly property var views: [chatView, formationView, notebookView, ideasTab, historyView, comporView, libraryView, voiceView, reaperView]
    readonly property var currentView: root.views[root.currentTab]

    Component.onCompleted: {
        if (atelierBridge.testTab >= 0) {
            root.currentTab = atelierBridge.testTab
        } else {
            root.currentTab = Math.max(0, Math.min(8, atelierBridge.savedTab()))
        }
        if (atelierBridge.testSection < 0) {
            for (let i = 3; i <= 8; ++i) {
                root.views[i].section = atelierBridge.savedSection(i)
            }
        }
    }

    onCurrentTabChanged: atelierBridge.saveNav(root.currentTab, root.currentView && root.currentView.section !== undefined ? root.currentView.section : 0)

    Connections {
        target: root.currentView
        ignoreUnknownSignals: true

        function onSectionChanged() {
            atelierBridge.saveNav(root.currentTab, root.currentView.section)
        }
    }

    // Painel escondido (outra aba, por exemplo): manda uma versão final provisória ao cérebro, sem fechar a proposta.
    // Só com a janela viva: com o programa fechando não se mexe na partitura.
    onVisibleChanged: {
        if (!visible && Window.window && Window.window.visible) {
            atelierBridge.flushLearning()
        }
    }

    // "Mandar ao chat" (aba Ideias) preenche a caixa de pedido: mostra a aba Chat.
    Connections {
        target: atelierBridge

        function onIdeaSentToChat() {
            root.currentTab = 0
        }

        function onMenuRequested() {
            tabMenu.open()   // só para a captura de tela
        }

        function onTabRequested(index) {
            root.currentTab = index
        }
    }

    // Só para o teste automático (ATELIER_AUTOTEST_MODE=qml): faz, pelas funções das próprias telas, o que o compositor faria
    // tocando nos botões (Compor, Biblioteca, Voz e Reaper) e confere o que o cérebro respondeu. Cada passo escreve [ok] ou
    // [FALHOU] no log do teste automático.
    QtObject {
        id: qmlTest

        property bool finished: false
        property int step: 0
        property int warmUp: 0   // o roteiro só começa depois de uns 18 s (o painel e a partitura precisam estar prontos)
        property int ticks: 0
        property string probe: ""
        property bool checkHidden: false
        property string waiting: ""
        property var hit: ({ "key": "", "ok": false, "data": null, "message": "" })   // a resposta que se esperava

        function note(ok, what, detail) {
            atelierBridge.autotestNote("  [" + (ok ? "ok" : "FALHOU") + "] " + what + (detail ? ": " + detail : ""))
        }

        function wait(key) {
            qmlTest.waiting = key
            qmlTest.ticks = 0
        }

        function run() {
            if (++qmlTest.warmUp < 5) {
                if (qmlTest.warmUp === 1) {
                    atelierBridge.autotestNote("  [roteiro da tela esquentando]")
                }
                return
            }
            if (qmlTest.waiting !== "") {
                if (qmlTest.probe !== "") {   // a faixa "Processando… / Cancelar" tem de estar na tela enquanto se espera
                    qmlTest.note(workStrip.visible && atelierBridge.workBusy, "A faixa Processando/Cancelar aparece durante: " + qmlTest.probe, String(atelierBridge.workLabel))
                    qmlTest.probe = ""
                }
                if (++qmlTest.ticks < 100) {
                    return
                }
                qmlTest.note(false, "esperando a resposta de " + qmlTest.waiting)
                qmlTest.waiting = ""
            }
            const last = qmlTest.hit
            if (qmlTest.step > 0 && qmlTest.checkHidden) {
                qmlTest.checkHidden = false
                qmlTest.note(!workStrip.visible && !atelierBridge.workBusy, "A faixa some quando a espera termina")
            }
            switch (qmlTest.step++) {
            case 0:
                atelierBridge.autotestNote("Q0 inicio pela tela")
                voiceView.chordSource = 2
                voiceView.chordText = "Cmaj7 | Am7 | Dm7 | G7"
                voiceView.useSelected = false
                voiceView.runChords()
                qmlTest.wait("chords")
                break
            case 1:
                qmlTest.note(last.ok && atelierBridge.hasProposal, "Voz: acordes do texto, pelo botão da tela", String(last.message).substring(0, 70))
                atelierBridge.rejectProposal()
                voiceView.runMap()
                qmlTest.wait("map")
                break
            case 2:
                qmlTest.note(last.ok && last.data.sections.length > 0, "Voz: mapa da peça, pelo botão da tela", String(last.message))
                atelierBridge.setLibraryFolder(atelierBridge.autotestEnv("ATELIER_AUTOTEST_BIBLIOTECA"))
                qmlTest.wait("pasta")
                break
            case 3:
                qmlTest.note(last.ok, "Biblioteca: escolher a pasta", String(last.message))
                atelierBridge.startJob("/v1/library/index", {})
                qmlTest.wait("job")
                break
            case 4:
                qmlTest.note(last.ok, "Biblioteca: ler a biblioteca", String(last.message))
                libraryView.query = "violinos"
                libraryView.runSearch()
                qmlTest.wait("search")
                break
            case 5:
                qmlTest.note(last.ok && last.data.resultados.length > 0 && libraryView.results !== null, "Biblioteca: procurar, pela função da tela", String(last.message))
                atelierBridge.selectMeasuresByNumber(1, 4)
                comporView.runAnalyze()
                qmlTest.probe = "uma ferramenta (analisar)"
                qmlTest.checkHidden = true
                qmlTest.wait("analyze")
                break
            case 6:
                qmlTest.note(last.ok && comporView.harmonyResult !== "", "Compor: analisar a harmonia, pela tela", String(last.message))
                atelierBridge.selectMeasuresByNumber(3, 4)
                atelierBridge.markTransition("a")
                atelierBridge.selectMeasuresByNumber(5, 6)
                atelierBridge.markTransition("b")
                comporView.transitionMode = "inserir"
                comporView.bridgeMeasures = 2
                comporView.runTransition()
                qmlTest.wait("transition")
                break
            case 7: {
                qmlTest.note(last.ok && comporView.options.length >= 1, "Compor: ligar as seções, pela tela", String(last.message))
                comporView.chooseOption(0)
                qmlTest.note(atelierBridge.hasProposal, "Compor: 'Usar a opção 1' põe a ponte em vermelho")
                const firstOption = comporView.optionsApplied
                atelierBridge.rejectProposal()
                qmlTest.note(firstOption && !atelierBridge.hasProposal, "Compor: Rejeitar desfaz")
                comporView.runReview()
                qmlTest.wait("review")
                break
            }
            case 8:
                qmlTest.note(last.ok && comporView.review !== null && comporView.review.comentarios.length > 0, "Compor: revisar, pela tela", String(last.message))
                reaperView.exportReaper()
                qmlTest.wait("reaperExport")
                break
            case 9:
                qmlTest.note(last.ok && reaperView.result !== null, "Reaper: exportar, pelo botão da tela", String(last.message))
                reaperView.pointTime = "00:00:05:00"
                reaperView.pointLabel = "Corte para a rua"
                reaperView.savePoint()
                qmlTest.wait("sceneSave")
                break
            case 10:
                qmlTest.note(last.ok && reaperView.scene !== null && reaperView.scene.pontos.length === 1, "Reaper: acrescentar um ponto da cena, pela tela", String(last.message))
                reaperView.exportCinema()
                qmlTest.wait("reaperExport")
                break
            case 11:
                qmlTest.note(last.ok, "Reaper: exportar com os marcadores, pela tela", String(last.message))
                atelierBridge.startJob("/v1/library/guide/generate", { "assuntos": ["cordas"] })
                qmlTest.probe = "uma tarefa da biblioteca (gerar o guia)"
                qmlTest.checkHidden = true
                qmlTest.wait("job")
                break
            case 12:
                qmlTest.note(last.ok, "Biblioteca: gerar o guia, pela tela", String(last.message))
                atelierBridge.autotestNote("=== teste automatico terminou ===")
                qmlTest.finished = true
                break
            default:
                qmlTest.finished = true
                break
            }
        }
    }


    // Só para o teste automático (ATELIER_AUTOTEST_MODE=qml2): o mesmo, para o ditado na Conversa, o guia importado do chat
    // (Biblioteca), a formação de big band (Formação) e a parte Big band de Compor. Use com obras/bigband_teste.musicxml,
    // o cérebro de teste com o ditado de mentira já instalado (FALSO_DITADO_INSTALADO=1), ATELIER_AUTOTEST_DITADO (pasta com
    // fala.wav) e ATELIER_AUTOTEST_GUIAS (pasta com harmonia-parte1.md e harmonia-parte2.md).
    QtObject {
        id: qmlTest2

        property bool finished: false
        property int step: 0
        property int warmUp: 0
        property int ticks: 0
        property string probe: ""
        property string waiting: ""
        property var savedFormation: []
        property var hit: ({ "key": "", "ok": false, "data": null, "message": "" })

        function note(ok, what, detail) {
            atelierBridge.autotestNote("  [" + (ok ? "ok" : "FALHOU") + "] " + what + (detail ? ": " + detail : ""))
        }

        function wait(key) {
            qmlTest2.waiting = key
            qmlTest2.ticks = 0
        }

        function guide(id) {
            for (let i = 0; i < libraryView.guides.length; ++i) {
                if (libraryView.guides[i].id === id) {
                    return libraryView.guides[i]
                }
            }
            return null
        }

        function savedNames() {
            const names = []
            for (let i = 0; i < atelierBridge.savedFormations.length; ++i) {
                names.push(atelierBridge.savedFormations[i].name)
            }
            return names
        }

        function run() {
            if (++qmlTest2.warmUp < 5) {
                if (qmlTest2.warmUp === 1) {
                    atelierBridge.autotestNote("  [roteiro da tela esquentando]")
                    qmlTest2.savedFormation = atelierBridge.formation   // devolvida no fim (e ao parar antes)
                }
                return
            }
            if (qmlTest2.waiting !== "") {
                if (qmlTest2.probe !== "") {
                    qmlTest2.note(workStrip.visible && atelierBridge.workBusy, "A faixa Processando/Cancelar aparece durante: " + qmlTest2.probe, String(atelierBridge.workLabel))
                    qmlTest2.probe = ""
                }
                if (++qmlTest2.ticks < 100) {
                    return
                }
                qmlTest2.note(false, "esperando a resposta de " + qmlTest2.waiting)
                qmlTest2.waiting = ""
            }
            const last = qmlTest2.hit
            const gi = libraryView.guideImport
            const bb = comporView.bigbandView
            // Só para as capturas de tela: ATELIER_AUTOTEST_PARAR_EM para o roteiro num passo, com a tela que interessa à vista.
            const stopAt = atelierBridge.autotestEnv("ATELIER_AUTOTEST_PARAR_EM")
            if (stopAt !== "" && (Number(stopAt) === qmlTest2.step || (stopAt === "botao" && qmlTest2.step === 0))) {
                atelierBridge.formation = qmlTest2.savedFormation
                if (qmlTest2.step === 0) {
                    chatView.dictation.confirming = stopAt !== "botao"   // "botao": o botão Baixar o ditado, antes de confirmar
                } else if (qmlTest2.step === 2) {
                    root.currentTab = 6
                    libraryView.section = 1
                } else if (qmlTest2.step === 8) {
                    root.currentTab = 1
                    formationView.bigbandBox.formOpen = true
                } else {
                    root.currentTab = 0
                }
                atelierBridge.autotestNote("=== teste automatico terminou ===")
                qmlTest2.finished = true
                return
            }
            switch (qmlTest2.step++) {
            case 0:
                atelierBridge.autotestNote("Q0 inicio pela tela (ditado, guia do chat, big band)")
                atelierBridge.command = "Orquestre"
                chatView.dictation.dictateFile(atelierBridge.autotestEnv("ATELIER_AUTOTEST_DITADO") + "/fala.wav")
                qmlTest2.probe = "o ditado (ouvindo a gravação)"
                qmlTest2.wait("dictationChat")
                break
            case 1:
                qmlTest2.note(last.ok && atelierBridge.command.indexOf("Orquestre ") === 0 && atelierBridge.command.indexOf("cordas") > 0,
                              "Conversa: o texto ditado entra na caixa, depois do que já estava, sem enviar", atelierBridge.command)
                qmlTest2.note(!atelierBridge.busy && atelierBridge.messages.length === 0, "Conversa: nada foi enviado ao chat")
                atelierBridge.command = ""
                gi.previewFiles([atelierBridge.autotestEnv("ATELIER_AUTOTEST_GUIAS") + "/harmonia-parte1.md", atelierBridge.autotestEnv("ATELIER_AUTOTEST_GUIAS") + "/harmonia-parte2.md"])
                qmlTest2.wait("guidePreview")
                break
            case 2: {
                const p = gi.preview
                qmlTest2.note(last.ok && p !== null && p.contagem.boas === 5 && p.contagem.repetidas === 1 && p.contagem.com_problema === 1 && gi.marked().length === 5
                              && p.partes.lidas.length === 2, "Biblioteca: prévia de 2 partes (5 boas, 1 repetida, 1 com problema; só as boas marcadas)",
                              last.ok ? gi.countsText(p) : last.message)
                let broken = null
                for (let i = 0; p && i < p.regras.length; ++i) {
                    if (p.regras[i].estado === "erro") {
                        broken = p.regras[i]
                    }
                }
                if (!broken) {
                    qmlTest2.note(false, "Biblioteca: a regra com problema")
                    qmlTest2.finished = true
                    return
                }
                gi.startEdit(broken)
                gi.editText = "Evite dobrar a terça do acorde maior nas vozes externas."
                gi.saveEdit()
                qmlTest2.wait("guideEdit")
                break
            }
            case 3: {
                const p = gi.preview
                qmlTest2.note(last.ok && p.contagem.com_problema === 0 && gi.marked().length === 6, "Biblioteca: Editar conserta a regra com problema e ela fica marcada",
                              last.ok ? gi.countsText(p) : last.message)
                gi.toggle(p.regras[0].n)   // desmarca a primeira
                qmlTest2.note(gi.marked().length === 5, "Biblioteca: desmarcar uma regra")
                gi.approve()
                qmlTest2.wait("guideCommit")
                break
            }
            case 4:
                qmlTest2.note(last.ok && last.data.regras_gravadas === 5 && gi.preview === null && gi.info !== "", "Biblioteca: Aprovar importa as 5 marcadas", gi.info)
                qmlTest2.wait("guide")
                atelierBridge.callTool("guide", "GET", "/v1/library/guide", {}, {})   // a lista relida (a tela também relê sozinha)
                break
            case 5: {
                const h = qmlTest2.guide("harmonia")
                qmlTest2.note(h !== null && h.existe && libraryView.imported(h) && h.origem === "importado do chat", "Biblioteca: a lista marca o guia importado do chat", h ? h.origem : "")
                libraryView.generateGuide(h, false)
                qmlTest2.note(libraryView.confirmGenerate === "harmonia" && !atelierBridge.workBusy, "Biblioteca: gerar um guia importado pede confirmação antes (nada começou)")
                libraryView.confirmGenerate = ""
                gi.topic = "harmonia"
                gi.inParts = true
                gi.part = 2
                gi.parts = 5
                gi.copyPrompt()
                qmlTest2.wait("guidePrompt")
                break
            }
            case 6:
                qmlTest2.note(last.ok && last.data.parte === 2 && last.data.de === 5 && last.data.assunto === "harmonia" && gi.info.indexOf("Copiado") === 0,
                              "Biblioteca: copiar o texto pronto (assunto e parte 2 de 5)", gi.info)
                atelierBridge.useBigbandFormation()
                qmlTest2.wait("bbFormation")
                break
            case 7:
                qmlTest2.note(last.ok && atelierBridge.formationSummary.indexOf("Bateria") > 0 && atelierBridge.formation.length === 10,
                              "Formação: a formação de big band vira a escolhida (com a bateria)", atelierBridge.formationSummary)
                atelierBridge.setProfile("bigband")
                qmlTest2.wait("perfil")
                break
            case 8:
                qmlTest2.note(qmlTest2.savedNames().indexOf("Big band") >= 0, "Formação: e fica guardada como a formação \"Big band\"", qmlTest2.savedNames().join(", "))
                qmlTest2.note(comporView.sectionNames.length === 6 && comporView.sectionNames[5] === "Big band", "Compor: a parte Big band aparece na obra de big band")
                atelierBridge.showTab(5)
                comporView.section = 5
                bb.loadStyles()
                qmlTest2.wait("bbStyles")
                break
            case 9:
                qmlTest2.note(last.ok && bb.styles !== null && bb.styles.baixo.length === 7 && bb.visible, "Big band: os estilos chegam e a parte aparece")
                bb.command = "drop 2 para saxs e trompetes"
                bb.understand()
                qmlTest2.wait("bbUnderstand")
                break
            case 10:
                qmlTest2.note(last.ok && bb.info !== "", "Big band: O que entendi", bb.info)
                atelierBridge.autotestSelectStaff(5, 0, 3)
                bb.arrange()
                qmlTest2.wait("bbArrange")
                break
            case 11:
                qmlTest2.note(last.ok && atelierBridge.hasProposal && atelierBridge.explanation.indexOf("Entendi") >= 0 && proposalFlickable.visible,
                              "Big band: Arranjar põe a proposta em vermelho e a explicação aparece embaixo", String(last.message).substring(0, 120))
                atelierBridge.rejectProposal()
                atelierBridge.autotestSelectStaff(0, 0, 7)
                bb.writeBass(false)
                qmlTest2.wait("bbBass")
                break
            case 12:
                qmlTest2.note(last.ok && atelierBridge.hasProposal, "Big band: Escrever o baixo", String(last.message).substring(0, 120))
                atelierBridge.rejectProposal()
                atelierBridge.autotestSelectStaff(0, 0, 7)
                bb.drumNotation = "barras"
                bb.writeDrums()
                qmlTest2.wait("bbDrums")
                break
            case 13:
                qmlTest2.note(last.ok && atelierBridge.hasProposal, "Big band: Escrever a bateria (em barras)", String(last.message).substring(0, 120))
                atelierBridge.rejectProposal()
                atelierBridge.formation = qmlTest2.savedFormation   // a formação do compositor volta como estava
                atelierBridge.autotestNote("=== teste automatico terminou ===")
                qmlTest2.finished = true
                break
            default:
                qmlTest2.finished = true
                break
            }
        }
    }

    Connections {
        target: atelierBridge

        function onQmlTestTick() {
            if (atelierBridge.autotestEnv("ATELIER_AUTOTEST_MODE") === "qml2") {
                if (!qmlTest2.finished) {
                    try {
                        qmlTest2.run()
                    } catch (e2) {
                        atelierBridge.autotestNote("  [FALHOU] erro no roteiro da tela: " + e2)
                        qmlTest2.finished = true
                    }
                }
                return
            }
            if (!qmlTest.finished) {
                try {
                    qmlTest.run()
                } catch (e) {
                    atelierBridge.autotestNote("  [FALHOU] erro no roteiro da tela: " + e)
                    qmlTest.finished = true
                }
            }
        }

        function onToolFinished(key, ok, data, message) {
            if (key === qmlTest.waiting) {
                qmlTest.hit = { "key": key, "ok": ok, "data": data, "message": message }
                qmlTest.waiting = ""
            }
            if (key === qmlTest2.waiting) {
                qmlTest2.hit = { "key": key, "ok": ok, "data": data, "message": message }
                qmlTest2.waiting = ""
            }
        }
    }

    NavigationPanel {
        id: navPanel
        name: "AtelierPanel"
        section: root.navigationSection
        order: root.navigationOrderStart
        direction: NavigationPanel.Vertical
    }

    ColumnLayout {
        anchors {
            fill: parent
            margins: 12
            rightMargin: 12 + (atelierBridge.testWidth > 0 ? Math.max(0, root.width - atelierBridge.testWidth) : 0)
        }

        spacing: 8

        // Indicador de conexão com o cérebro
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            Rectangle {
                id: statusDot

                Layout.preferredWidth: 12
                Layout.preferredHeight: 12
                Layout.alignment: Qt.AlignTop | Qt.AlignHCenter
                Layout.topMargin: 3

                radius: 6
                color: atelierBridge.connected ? "#2E9E5B" : "#C0392B"
            }

            StyledTextLabel {
                id: statusLabel

                Layout.fillWidth: true

                text: atelierBridge.statusText
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 3
            }
        }

        // Obra sem arquivo: o caderno funciona, mas só fica guardado se a obra for salva
        StyledTextLabel {
            Layout.fillWidth: true

            visible: !atelierBridge.workSaved
            text: qsTrc("atelier", "Salve a obra para guardar o caderno.")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
        }

        // Cópia restaurada: divide o caderno e os backups com a obra original
        StyledTextLabel {
            Layout.fillWidth: true

            visible: atelierBridge.restoredNote !== ""
            text: atelierBridge.restoredNote
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // Primeira linha: a lista de abas em grupos, mais dois botões fixos (Conversa e Compor). Segunda linha: as partes da aba.
        RowLayout {
            Layout.fillWidth: true
            spacing: 4

            TabMenu {
                id: tabMenu

                Layout.fillWidth: true

                current: root.currentTab
                navigationPanel: navPanel
                navigationRow: 0
                groups: [
                    { "title": qsTrc("atelier", "Escrever"), "items": [{ "label": qsTrc("atelier", "Conversa"), "stack": 0 },
                                                                          { "label": qsTrc("atelier", "Compor"), "stack": 5 },
                                                                          { "label": qsTrc("atelier", "Voz"), "stack": 7 }] },
                    { "title": qsTrc("atelier", "Obra"), "items": [{ "label": qsTrc("atelier", "Formação"), "stack": 1 },
                                                                     { "label": qsTrc("atelier", "Caderno"), "stack": 2 },
                                                                     { "label": qsTrc("atelier", "Ideias"), "stack": 3 },
                                                                     { "label": qsTrc("atelier", "Versões e Backups"), "stack": 4 }] },
                    { "title": qsTrc("atelier", "Consultar"), "items": [{ "label": qsTrc("atelier", "Biblioteca"), "stack": 6 }] },
                    { "title": qsTrc("atelier", "Exportar"), "items": [{ "label": qsTrc("atelier", "Reaper"), "stack": 8 }] }
                ]

                onPicked: function(stack) {
                    root.currentTab = stack
                }
            }

            FlatButton {
                icon: IconCode.LYRICS
                accentButton: root.currentTab === 0
                toolTipTitle: qsTrc("atelier", "Conversa")
                accessible.name: qsTrc("atelier", "Conversa")

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 1

                onClicked: root.currentTab = 0
            }

            FlatButton {
                icon: IconCode.MUSIC_NOTES
                accentButton: root.currentTab === 5
                toolTipTitle: qsTrc("atelier", "Compor")
                accessible.name: qsTrc("atelier", "Compor")

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 2

                onClicked: root.currentTab = 5
            }
        }

        SubNav {
            Layout.fillWidth: true

            visible: model.length > 0
            model: root.currentView && root.currentView.sectionNames ? root.currentView.sectionNames : []
            currentIndex: root.currentView && root.currentView.section !== undefined ? root.currentView.section : 0
            navigationPanel: navPanel
            navigationRow: 1

            onPicked: function(index) {
                root.currentView.section = index
            }
        }

        StackLayout {
            id: stackLayout

            Layout.fillWidth: true
            Layout.fillHeight: true

            currentIndex: root.currentTab

            ChatView {
                id: chatView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 10
            }

            FormationView {
                id: formationView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 20
            }

            NotebookView {
                id: notebookView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 30
            }

            IdeasTab {
                id: ideasTab

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 1000
            }

            HistoryView {
                id: historyView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 5000
            }

            ComporView {
                id: comporView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 100
            }

            LibraryView {
                id: libraryView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 2000
            }

            VoiceView {
                id: voiceView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 3000
            }

            ReaperView {
                id: reaperView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 4000
            }
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // O que o Atelier está fazendo (o chat ou uma ação de qualquer aba): o tempo passa e dá para parar de esperar. Enquanto
        // isso nenhum botão de pedido funciona, para duas propostas não se atropelarem.
        RowLayout {
            id: workStrip

            Layout.fillWidth: true
            spacing: 8

            visible: atelierBridge.workBusy

            StyledTextLabel {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Processando… %1 s").arg(atelierBridge.toolSeconds) + "\n" + atelierBridge.workLabel
                      + "\n" + qsTrc("atelier", "Os botões de pedido voltam quando terminar.")
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 5
            }

            FlatButton {
                text: qsTrc("atelier", "Cancelar")
                minWidth: 0

                navigation.panel: navPanel
                navigation.row: 9999
                navigation.column: 0

                onClicked: atelierBridge.cancelWork()
            }
        }

        // A explicação da proposta que está em vermelho (no Chat ela já aparece ali)
        StyledFlickable {
            id: proposalFlickable

            Layout.fillWidth: true
            Layout.preferredHeight: Math.min(contentHeight, 90)

            visible: root.currentTab !== 0 && atelierBridge.hasProposal && atelierBridge.explanation !== ""

            contentWidth: width
            contentHeight: proposalLabel.implicitHeight

            StyledTextLabel {
                id: proposalLabel

                width: proposalFlickable.width

                text: atelierBridge.explanation
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignTop
                wrapMode: Text.WordWrap
                maximumLineCount: -1
            }
        }

        // Há música em vermelho esperando uma resposta (de qualquer aba)
        StyledTextLabel {
            Layout.fillWidth: true

            visible: atelierBridge.hasProposal && root.currentTab !== 0
            text: qsTrc("atelier", "Há música em vermelho na partitura: aceite ou rejeite.")
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 2
        }

        // Aceitar e Rejeitar valem para a proposta pendente e ficam visíveis em todas as abas
        RowLayout {
            Layout.fillWidth: true
            spacing: 8

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Aceitar")
                enabled: atelierBridge.hasProposal
                accentButton: atelierBridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 10000
                navigation.column: 0

                onClicked: atelierBridge.acceptProposal()
            }

            FlatButton {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Rejeitar")
                enabled: atelierBridge.hasProposal
                accentButton: atelierBridge.hasProposal

                navigation.panel: navPanel
                navigation.row: 10000
                navigation.column: 1

                onClicked: atelierBridge.rejectProposal()
            }
        }
    }
}
