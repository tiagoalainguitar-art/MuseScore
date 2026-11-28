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
    // 6 Biblioteca, 7 Voz, 8 Reaper, 9 Gravar). Lembrada entre uma sessão e outra, junto com a parte de cada aba.
    property int currentTab: 0
    readonly property var views: [chatView, formationView, notebookView, ideasTab, historyView, comporView, libraryView, voiceView, reaperView, gravarView]
    readonly property var currentView: root.views[root.currentTab]

    Component.onCompleted: {
        if (atelierBridge.testTab >= 0) {
            root.currentTab = atelierBridge.testTab
        } else {
            root.currentTab = Math.max(0, Math.min(9, atelierBridge.savedTab()))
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
                formationView.bigbandBox.confirmFormation = true
                qmlTest2.note(formationView.bigbandBox.confirmText().indexOf("será trocada") > 0 && !atelierBridge.workBusy,
                              "Formação: Usar a formação de big band pede confirmação antes de trocar", formationView.bigbandBox.confirmText())
                formationView.bigbandBox.useFormation()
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
                qmlTest2.note(atelierBridge.bigbandFormationName() === "Big band (2)" && formationView.bigbandBox.confirmText().indexOf("Big band (2)") > 0,
                              "Formação: usar de novo não sobrescreve a guardada (a próxima seria \"Big band (2)\", e a confirmação diz)", atelierBridge.bigbandFormationName())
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
                qmlTest2.note(last.ok && bb.info !== "" && bb.plan !== null && bb.planCommand === bb.command, "Big band: O que entendi (o plano fica para o Arranjar)", bb.info)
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
                bb.writeDrums()
                qmlTest2.wait("bbDrums")
                break
            case 13:
                qmlTest2.note(last.ok && atelierBridge.hasProposal, "Big band: Escrever a bateria (levada escrita)", String(last.message).substring(0, 120))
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

    // Só para o teste automático (ATELIER_AUTOTEST_MODE=gravar): a área Gravar e o ditado pelo microfone, pelas funções das
    // próprias telas. Use com ui3/obras/gravar.musicxml (violino e piano, 3/4, Ré menor, semínima = 96), o cérebro de teste da
    // onda B (ui3/cerebro_ui3.py: microfone e alto-falante de mentira, ditado de mentira já instalado com
    // FALSO_DITADO_INSTALADO=1, e FALSO_IDEIA=1 com a pasta de ideias no config.json, para a gravação "Refrão" do celular).
    QtObject {
        id: qmlTest3

        property bool finished: false
        property int step: 0
        property int warmUp: 0
        property int ticks: 0
        property int sleep: 0
        property string waiting: ""
        property string firstTake: ""
        property string secondTake: ""
        property int partsBefore: 0
        property var hit: ({ "key": "", "ok": false, "data": null, "message": "" })

        function note(ok, what, detail) {
            atelierBridge.autotestNote("  [" + (ok ? "ok" : "FALHOU") + "] " + what + (detail ? ": " + detail : ""))
        }

        function wait(key) {
            qmlTest3.waiting = key
            qmlTest3.ticks = 0
        }

        function phoneTake() {
            for (let i = 0; i < gravarView.takes.length; ++i) {
                if (gravarView.takes[i].origem === "celular") {
                    return gravarView.takes[i]
                }
            }
            return null
        }

        function run() {
            if (++qmlTest3.warmUp < 5) {
                if (qmlTest3.warmUp === 1) {
                    atelierBridge.autotestNote("  [roteiro da tela esquentando]")
                }
                return
            }
            if (qmlTest3.sleep > 0) {
                --qmlTest3.sleep
                return
            }
            if (qmlTest3.waiting !== "") {
                if (++qmlTest3.ticks < 100) {
                    return
                }
                qmlTest3.note(false, "esperando a resposta de " + qmlTest3.waiting)
                qmlTest3.waiting = ""
            }
            const last = qmlTest3.hit
            const gv = gravarView
            // Só para as capturas de tela: ATELIER_AUTOTEST_PARAR_EM para o roteiro num passo, com a tela que interessa à vista.
            const stopAt = atelierBridge.autotestEnv("ATELIER_AUTOTEST_PARAR_EM")
            if (stopAt !== "" && Number(stopAt) === qmlTest3.step) {
                gv.hintsOpen = qmlTest3.step <= 3   // no começo, com as indicações abertas
                atelierBridge.autotestNote("=== teste automatico terminou ===")
                qmlTest3.finished = true
                return
            }
            switch (qmlTest3.step++) {
            case 0: {
                atelierBridge.autotestNote("G0 inicio pela tela (gravar, ouvir, enviar, corrigir, celular, ditado)")
                root.currentTab = 9
                qmlTest3.partsBefore = atelierBridge.partList().length
                const d = atelierBridge.scoreDefaults()
                qmlTest3.note(d.time_signature === "3/4" && Math.round(d.bpm) === 96 && d.key_fifths === -1 && d.key_mode === "menor",
                              "A ponte lê da partitura o compasso, o andamento e o tom do ponto de inserção", JSON.stringify(d))
                qmlTest3.note(gv.defaultsText() === "3/4 · semínima = 96 · Ré menor", "A tela mostra o que a partitura diz, em português", gv.defaultsText())
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            }
            case 1:
                qmlTest3.note(last.ok && gv.takes.length === 0 && gv.phone.length === 1 && gv.phone[0].rotulo === "Refrão" && gv.phone[0].papel === "melodia",
                              "A lista mostra a gravação do celular, com o nome e o papel", JSON.stringify(gv.phone))
                gv.nextHints.text = "12/8, blues lento"
                gv.checkHints()
                qmlTest3.wait("gravarDicas")
                break
            case 2:
                qmlTest3.note(last.ok && gv.understood.indexOf("Vou usar") === 0 && gv.understood.indexOf("12/8") >= 0,
                              "Indicações da próxima gravação: o que vou usar aparece embaixo", gv.understood)
                gv.nextHints.clear()   // "Limpar as indicações": a prévia também se atualiza
                gv.source = "guitarra"
                gv.record()
                qmlTest3.wait("recordStart")
                break
            case 3:
                qmlTest3.note(last.ok && gv.recording, "Gravar: o cérebro começa a gravar (microfone de mentira)", JSON.stringify(atelierBridge.recorder))
                qmlTest3.sleep = 6
                break
            case 4: {
                const r = atelierBridge.recorder
                qmlTest3.note(gv.recording && Number(r.segundos) > 2 && Number(r.nivel) > 0.2, "Gravando: o tempo passa e o medidor de volume mexe",
                              "segundos=" + r.segundos + " nivel=" + r.nivel)
                gv.stop()
                qmlTest3.wait("recordStop")
                break
            }
            case 5:
                qmlTest3.note(last.ok && !!last.data.take && last.data.take.fonte === "guitarra" && JSON.stringify(last.data.take.dicas) === "{}",
                              "Parar: a gravação vira uma tomada de guitarra, sem as indicações apagadas antes de gravar",
                              last.ok ? JSON.stringify(last.data.take.dicas) : last.message)
                qmlTest3.firstTake = last.ok ? last.data.take.id : ""
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 6:
                qmlTest3.note(!gv.recording && gv.takes.length === 1 && gv.takes[0].id === qmlTest3.firstTake && gv.takes[0].origem === "gravação",
                              "A tomada aparece na lista e o medidor some", gv.takes.length + " tomada(s)")
                gv.rename(gv.takes[0], "Riff do tema")
                qmlTest3.wait("gravarAlterar")
                break
            case 7:
                qmlTest3.note(last.ok && last.data.rotulo === "Riff do tema", "O nome da tomada fica guardado", last.ok ? last.data.rotulo : last.message)
                gv.setRole(gv.takes[0], "introdução")
                qmlTest3.wait("gravarAlterar")
                break
            case 8:
                qmlTest3.note(last.ok && last.data.papel === "introdução", "O papel (introdução) fica guardado")
                gv.play(qmlTest3.firstTake, false)
                qmlTest3.wait("play")
                break
            case 9:
                qmlTest3.note(last.ok && gv.isPlaying(qmlTest3.firstTake), "Ouvir: o cérebro toca a tomada", JSON.stringify(atelierBridge.player))
                atelierBridge.callTool("testeSaida", "GET", "/teste/saida", {}, {})
                qmlTest3.wait("testeSaida")
                break
            case 10:
                qmlTest3.note(last.ok && last.data.tocado === 1 && last.data.ultimo_s > 3, "O som foi para a saída do cérebro (de mentira)", JSON.stringify(last.data))
                gv.play(qmlTest3.firstTake, false)   // de novo: para
                qmlTest3.sleep = 2
                break
            case 11:
                qmlTest3.note(!gv.isPlaying(qmlTest3.firstTake), "Parar a reprodução")
                gv.source = "canto"   // o painel muda para a PRÓXIMA gravação: a tomada continua de guitarra
                gv.useSelected = false
                gv.send(qmlTest3.firstTake)
                qmlTest3.wait("gravarEnviar")
                break
            case 12: {
                const t = last.ok ? last.data.transcricao : null
                qmlTest3.note(last.ok && atelierBridge.hasProposal && gv.lastTakeId === qmlTest3.firstTake && atelierBridge.partList().length === qmlTest3.partsBefore + 1,
                              "Enviar para a partitura: proposta em vermelho numa pauta nova, e a tomada fica marcada como a que está na partitura", gv.lastTakeId)
                qmlTest3.note(!!t && t.fonte === "guitarra" && !t.fonte_auto, "A tomada gravada como guitarra continua guitarra (o painel em Canto não muda)", t ? t.fonte : last.message)
                qmlTest3.note(!!t && t.compasso === "3/4" && t.compasso_origem === "partitura" && t.tom_origem === "partitura" && t.resumo.indexOf("leitor") < 0,
                              "Sem indicação, valem o compasso e o tom da partitura", t ? t.resumo : "")
                qmlTest3.note(atelierBridge.explanation.indexOf("Entendi") >= 0 && proposalFlickable.visible, "O Entendi aparece uma vez, embaixo, junto de Aceitar e Rejeitar")
                qmlTest3.sleep = 2   // a prévia da correção que a tela pede sozinha chega antes
                break
            }
            case 13:
                gv.correction.meter = "4/4"
                gv.checkCorrection()
                qmlTest3.wait("gravarDicasTomada")
                break
            case 14:
                qmlTest3.note(last.ok && gv.correctUnderstood.indexOf("compasso 4/4") >= 0, "Corrigir esta gravação: a prévia diz o que vai valer", gv.correctUnderstood)
                gv.retry()
                qmlTest3.wait("gravarEnviar")
                break
            case 15: {
                const t = last.ok ? last.data.transcricao : null
                qmlTest3.note(last.ok && atelierBridge.hasProposal && !!t && t.compasso === "4/4" && t.compasso_origem === "dica"
                              && atelierBridge.partList().length === qmlTest3.partsBefore + 1,
                              "Tentar de novo troca a proposta desta gravação (sem empilhar outra pauta)", t ? t.compasso + " " + t.compasso_origem : last.message)
                qmlTest3.note(last.ok && !!last.data.take && last.data.take.dicas.time_signature === "4/4", "A correção fica guardada na gravação")
                gv.bringPhone(gv.phone[0], "Refrão do celular", false)
                qmlTest3.wait("gravarImportar")
                break
            }
            case 16:
                qmlTest3.note(last.ok && last.data.origem === "celular" && last.data.rotulo === "Refrão do celular" && last.data.papel === "melodia",
                              "Celular: dar um nome traz a gravação para as tomadas (o papel fica)")
                qmlTest3.secondTake = last.ok ? last.data.id : ""
                qmlTest3.sleep = 1
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 17:
                // Outra gravação com a da tomada A ainda em vermelho: nada é aceito nem jogado fora sem o compositor decidir
                gv.send(qmlTest3.secondTake)
                qmlTest3.note(gv.notice.indexOf("proposta esperando") >= 0 && atelierBridge.hasProposal && gv.lastTakeId === qmlTest3.firstTake
                              && !atelierBridge.workBusy && atelierBridge.partList().length === qmlTest3.partsBefore + 1,
                              "Tomada A em vermelho e Enviar na tomada B: o envio espera, a proposta de A continua", gv.notice)
                atelierBridge.acceptProposal()
                qmlTest3.wait("gravarEnviado")
                break
            case 18:
                qmlTest3.note(last.ok && last.data.status === "enviado" && gv.lastTakeId === "", "Aceitar marca a tomada A como enviada")
                gv.send(qmlTest3.secondTake)
                qmlTest3.wait("gravarEnviar")
                break
            case 19:
                qmlTest3.note(last.ok && atelierBridge.hasProposal && gv.lastTakeId === qmlTest3.secondTake, "Agora a tomada B vai para a partitura", gv.lastTakeId)
                atelierBridge.rejectProposal()
                qmlTest3.note(gv.lastTakeId === "" && gv.correctUnderstood === "", "Rejeitar: a tomada B deixa de ser a que está na partitura")
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 20: {
                let a = null
                for (let i = 0; i < gv.takes.length; ++i) {
                    if (gv.takes[i].id === qmlTest3.firstTake) {
                        a = gv.takes[i]
                    }
                }
                qmlTest3.note(gv.phone.length === 0 && gv.takes.length === 2 && a !== null && a.status === "enviado", "A lista: A enviada e B do celular")
                gv.remove(qmlTest3.phoneTake())
                qmlTest3.wait("gravarApagar")
                break
            }
            case 21:
                qmlTest3.note(last.ok && last.data.apagado === true, "Apagar manda a tomada para a lixeira")
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 22:
                qmlTest3.note(gv.takes.length === 1 && gv.deleted.length === 1 && gv.phone.length === 0, "Ver as apagadas mostra a da lixeira (e a ideia não volta como do celular)")
                gv.restore(gv.deleted[0])
                qmlTest3.wait("gravarRestaurar")
                break
            case 23:
                qmlTest3.note(last.ok && last.data.apagado === false, "Restaurar traz a gravação de volta")
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 24:
                qmlTest3.note(gv.takes.length === 2 && gv.deleted.length === 0, "A lista volta a ter as duas")
                gv.metronome = true
                gv.countIn = 1
                gv.nextHints.tempo = "lento"
                gv.record()
                qmlTest3.wait("recordStart")
                break
            case 25:
                qmlTest3.note(last.ok && !!atelierBridge.recorder.metronomo && atelierBridge.recorder.metronomo.compasso === "3/4",
                              "Metrônomo ligado: grava com contagem e clique, no compasso da partitura", JSON.stringify(atelierBridge.recorder.metronomo))
                qmlTest3.note(gv.recording, "Enquanto grava, Ouvir fica desligado", "")
                qmlTest3.sleep = 2
                break
            case 26:
                gv.cancel()
                qmlTest3.wait("recordCancel")
                break
            case 27:
                gv.metronome = false
                gv.nextHints.load({})
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 28:
                qmlTest3.note(!gv.recording && gv.takes.length === 2, "Cancelar descarta a gravação (nenhuma tomada nova)")
                root.currentTab = 0
                atelierBridge.command = "Orquestre"
                chatView.dictation.toggleMic()
                qmlTest3.wait("recordStart")
                break
            case 29:
                qmlTest3.note(last.ok && chatView.dictation.micRecording && dictationStrip.visible && atelierBridge.dictationOwner === "dictationChat",
                              "Conversa: o microfone grava o ditado e a faixa Parar o ditado aparece", JSON.stringify(atelierBridge.recorder))
                atelierBridge.callTool("lento", "GET", "/v1/lento?segundos=6", {}, { "busy": true, "label": "Uma ação comprida (teste)" })
                qmlTest3.sleep = 2
                break
            case 30:
                qmlTest3.note(atelierBridge.workBusy && stopDictationButton.visible && stopDictationButton.enabled,
                              "Com outra ação em andamento, Parar o ditado continua valendo")
                atelierBridge.stopDictation()
                qmlTest3.wait("dictationChat")
                break
            case 31:
                qmlTest3.note(last.ok && atelierBridge.command.indexOf("Orquestre ") === 0 && atelierBridge.command.indexOf("cordas") > 0,
                              "Parar: o texto ditado entra na caixa, depois do que já estava (mesmo com a outra ação rodando)", atelierBridge.command)
                qmlTest3.note(!atelierBridge.busy && atelierBridge.messages.length === 0 && atelierBridge.dictationOwner === "", "Nada foi enviado ao chat")
                qmlTest3.wait("lento")
                break
            case 32:
                // Um ditado que o painel não começou (como depois de fechar e abrir o painel): a ponte pergunta ao cérebro ao abrir
                root.currentTab = 9
                atelierBridge.command = ""
                atelierBridge.callTool("ditadoSolto", "POST", "/v1/dictation/gravar/iniciar", { "max_segundos": 2 }, {})
                qmlTest3.wait("ditadoSolto")
                break
            case 33:
                atelierBridge.checkRecorderOnOpen()
                qmlTest3.sleep = 6
                break
            case 34:
                qmlTest3.note(atelierBridge.recorder.estado === "limite" && dictationStrip.visible && stopDictationButton.visible
                              && atelierBridge.dictationOwner === "dictationChat" && String(atelierBridge.recorder.aviso).indexOf("limite") >= 0,
                              "Ao abrir: o ditado em andamento aparece (na aba Gravar) e no limite o cérebro fecha o microfone sozinho", JSON.stringify(atelierBridge.recorder))
                atelierBridge.stopDictation()
                qmlTest3.wait("dictationChat")
                break
            case 35:
                qmlTest3.note(last.ok && atelierBridge.command.indexOf("cordas") >= 0, "Parar o ditado: o texto vai para a Conversa", atelierBridge.command)
                atelierBridge.command = ""
                chatView.dictation.toggleMic()
                qmlTest3.wait("recordStart")
                break
            case 36:
                qmlTest3.sleep = 2
                break
            case 37:
                atelierBridge.cancelRecording()
                qmlTest3.wait("recordCancel")
                break
            case 38:
                qmlTest3.note(last.ok && atelierBridge.dictationOwner === "" && atelierBridge.command === "", "Cancelar o ditado: nada é escrito")
                gv.refresh()
                qmlTest3.wait("gravarLista")
                break
            case 39:
                qmlTest3.note(atelierBridge.recorder.estado === "parado" && gv.takes.length === 2, "O microfone parou e o ditado não vira tomada")
                atelierBridge.autotestNote("=== teste automatico terminou ===")
                qmlTest3.finished = true
                break
            default:
                qmlTest3.finished = true
                break
            }
        }
    }

    Connections {
        target: atelierBridge

        function onQmlTestTick() {
            if (atelierBridge.autotestEnv("ATELIER_AUTOTEST_MODE") === "gravar") {
                if (!qmlTest3.finished) {
                    try {
                        qmlTest3.run()
                    } catch (e3) {
                        atelierBridge.autotestNote("  [FALHOU] erro no roteiro da tela: " + e3)
                        qmlTest3.finished = true
                    }
                }
                return
            }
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
            if (key === qmlTest3.waiting) {
                qmlTest3.hit = { "key": key, "ok": ok, "data": data, "message": message }
                qmlTest3.waiting = ""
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
                                                                          { "label": qsTrc("atelier", "Gravar"), "stack": 9 },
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

            FlatButton {
                icon: IconCode.WAVEFORM   // o microfone é o do ditado; Gravar tem o desenho de onda
                accentButton: root.currentTab === 9
                toolTipTitle: qsTrc("atelier", "Gravar")
                toolTipDescription: qsTrc("atelier", "Cante ou toque; ouça e, se gostar, envie para a partitura.")
                accessible.name: qsTrc("atelier", "Gravar")

                navigation.panel: navPanel
                navigation.row: 0
                navigation.column: 3

                onClicked: root.currentTab = 9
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

            GravarView {
                id: gravarView

                bridge: atelierBridge
                navigationPanel: navPanel
                navigationRowStart: 6000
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
                // só quando há o que cancelar (um pedido ao cérebro ou uma tarefa); a partitura nova de big band, por exemplo, não
                visible: atelierBridge.workCancellable
                text: qsTrc("atelier", "Cancelar")
                minWidth: 0

                navigation.panel: navPanel
                navigation.row: 9999
                navigation.column: 0

                onClicked: atelierBridge.cancelWork()
            }
        }

        // Um ditado gravando (de qualquer campo, ou que ficou gravando com o painel fechado): sempre dá para parar, em qualquer
        // aba, mesmo com outra ação em andamento.
        ColumnLayout {
            id: dictationStrip

            readonly property var rec: atelierBridge.recorder
            readonly property bool active: rec.finalidade === "ditado" && (rec.estado === "gravando" || rec.estado === "contagem" || rec.estado === "limite")

            Layout.fillWidth: true
            spacing: 4
            visible: dictationStrip.active || atelierBridge.dictationStopping

            StyledTextLabel {
                Layout.fillWidth: true

                text: atelierBridge.dictationStopping ? qsTrc("atelier", "Escrevendo o que você falou…")
                      : (dictationStrip.rec.estado === "limite" ? (dictationStrip.rec.aviso || "")
                         : qsTrc("atelier", "Gravando o ditado… %1 s (até 2 minutos)").arg(Math.floor(Number(dictationStrip.rec.segundos) || 0)))
                font: ui.theme.bodyBoldFont
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.WordWrap
                maximumLineCount: 5
            }

            RowLayout {
                Layout.fillWidth: true
                visible: dictationStrip.active && !atelierBridge.dictationStopping
                spacing: 6

                FlatButton {
                    id: stopDictationButton

                    Layout.fillWidth: true
                    text: qsTrc("atelier", "Parar o ditado")
                    accentButton: true
                    minWidth: 0
                    navigation.panel: navPanel
                    navigation.row: 9998
                    navigation.column: 0
                    onClicked: atelierBridge.stopDictation()
                }

                FlatButton {
                    text: qsTrc("atelier", "Cancelar")
                    minWidth: 0
                    navigation.panel: navPanel
                    navigation.row: 9998
                    navigation.column: 1
                    onClicked: atelierBridge.cancelRecording()
                }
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
