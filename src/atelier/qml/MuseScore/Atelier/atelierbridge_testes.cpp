/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Teste automático das ferramentas (modos inserir, ferramentas, compor, biblioteca, voz e reaper). Só roda com
 * ATELIER_AUTOTEST=1 e um cérebro de teste em ATELIER_BRAIN_URL (ver fork/LEIA-ME.md). Cada passo escreve uma linha em
 * %LOCALAPPDATA%\Atelier\logs\autotest.log; "[ok]" e "[FALHOU]" dizem se o que se esperava aconteceu.
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSettings>

#include "engraving/dom/chordrest.h"
#include "engraving/dom/instrument.h"
#include "engraving/dom/keysig.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/part.h"
#include "engraving/dom/score.h"
#include "engraving/dom/staff.h"

#include "notation/inotation.h"
#include "notation/inotationinteraction.h"
#include "notation/notationtypes.h"

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::engraving;
using namespace mu::notation;

namespace {
//! A armadura (o número de sustenidos; bemóis negativos) em vigor no começo de um compasso, na primeira pauta.
int keyAt(const INotationPtr& notation, int measureIdx)
{
    Score* score = notation->elements()->msScore();
    const Measure* m = score->crMeasure(measureIdx);
    return m ? static_cast<int>(score->staff(0)->key(m->tick())) : -99;
}

QVariantList optionsOf(const QVariant& data)
{
    return data.toMap().value(QStringLiteral("opcoes")).toList();
}
}

void AtelierBridge::autotestFerramentasStep(const INotationPtr& notation)
{
    const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    const auto yesNo = [](bool value) { return value ? QStringLiteral("sim") : QStringLiteral("nao"); };
    const auto log = [this](const QString& line) { autotestLog(line); };
    const auto check = [this](const QString& what, bool ok, const QString& detail = QString()) {
        autotestLog(QStringLiteral("  [%1] %2%3").arg(ok ? QStringLiteral("ok") : QStringLiteral("FALHOU"), what,
                                                      detail.isEmpty() ? QString() : QStringLiteral(": ") + detail));
    };
    const auto finish = [this]() {
        if (testTab() >= 0) {
            emit tabRequested(testTab());   // deixa a aba pedida na tela (para a captura de tela)
        }
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ABA2")) {
            emit tabRequested(qEnvironmentVariableIntValue("ATELIER_AUTOTEST_ABA2"));   // troca de aba depois do roteiro (captura de tela)
        }
        if (testMenu()) {
            emit menuRequested();
        }
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
    };
    // Faz um pedido às ferramentas e marca que a resposta dessa chave ainda não chegou.
    const auto call = [this](const QString& key, const QString& verb, const QString& path, const QJsonObject& body,
                             const QVariantMap& options) {
        m_autotestMemo.remove(QStringLiteral("res:") + key);
        callTool(key, verb, path, body.toVariantMap(), options);
    };
    // Espera (até ~3,5 min) a resposta de uma chave; devolve verdadeiro enquanto ainda não chegou.
    const auto waitTool = [this](const QString& key) {
        if (!m_autotestMemo.contains(QStringLiteral("res:") + key) && ++m_autotestWaitTicks < 300) {
            --m_autotestStep;
            return true;
        }
        m_autotestWaitTicks = 0;
        return false;
    };
    const auto result = [this](const QString& key) { return m_autotestMemo.value(QStringLiteral("res:") + key).toMap(); };
    const auto snapshot = [this, &notation]() {
        return autotestSnapshot() + QStringLiteral(" compassos=") + QString::number(notation->elements()->msScore()->nmeasures());
    };

    if (m_autotestStep == 0 && !m_autotestMemo.contains(QStringLiteral("ligado"))) {
        m_autotestMemo[QStringLiteral("ligado")] = true;
        connect(this, &AtelierBridge::toolFinished, this, [this](const QString& key, bool ok, const QVariant& data, const QString& message) {
            m_autotestMemo[QStringLiteral("res:") + key] = QVariantMap { { "ok", ok }, { "data", data }, { "message", message } };
        });
    }

    // O modo "qml" roda dentro do painel (AtelierPanel.qml): usa as funções das próprias telas, como os botões. Aqui não há o que fazer.
    if (mode == QLatin1String("qml") || mode == QLatin1String("qml2") || mode == QLatin1String("gravar")) {
        emit qmlTestTick();   // o relógio do teste continua; quem anda é o painel
        return;
    }

    // ---------------------------------------------------------------------------------------- inserir
    // Transição com compassos novos (insert_measures): a ponte entra entre A e B, com a armadura de A, numa única ação de
    // desfazer. Use com ui_inserir.musicxml (violino e violoncelo, 8 compassos, B em Sol maior) e o cérebro de teste.
    if (mode == QLatin1String("inserir")) {
        Score* score = notation->elements()->msScore();
        const auto proposal = [](const QJsonObject& insert) {
            // Uma proposta feita à mão: só a inserção (as posições valem para a partitura de 8 compassos).
            return QJsonObject { { "proposal_id", "teste-inserir" }, { "explanation", "Proposta de teste." },
                                 { "operations", QJsonArray { insert } } };
        };
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("I0 inicio:           ") + snapshot());
            m_autotestMemo[QStringLiteral("inicio")] = autotestSnapshot();
            m_autotestMemo[QStringLiteral("compassos0")] = static_cast<int>(score->nmeasures());
            m_autotestMemo[QStringLiteral("undo0")] = static_cast<int>(notation->undoStack()->currentStateIndex());
            m_autotestMemo[QStringLiteral("chaveA")] = keyAt(notation, 3);
            m_autotestMemo[QStringLiteral("chaveB")] = keyAt(notation, 4);
            log(QStringLiteral("  armadura no compasso 4 (A)=") + QString::number(keyAt(notation, 3)) + QStringLiteral(" no compasso 5 (B)=")
                + QString::number(keyAt(notation, 4)));
            selectMeasures(notation, 2, 3);   // fim de A: compassos 3 e 4
            break;
        case 1:
            markTransition(QStringLiteral("a"));
            selectMeasures(notation, 4, 5);   // começo de B: compassos 5 e 6
            break;
        case 2:
            markTransition(QStringLiteral("b"));
            log(QStringLiteral("I1 marcas:           A=") + m_marks.value("a").toMap().value("text").toString() + QStringLiteral(" B=")
                + m_marks.value("b").toMap().value("text").toString() + QStringLiteral(" intervalo entre A e B=")
                + QString::number(m_marks.value("gap").toInt()));
            call(QStringLiteral("transition"), QStringLiteral("POST"), QStringLiteral("/v1/transition"),
                 { { "bridge_measures", 2 }, { "mode", "inserir" }, { "variantes", 2 }, { "techniques", QJsonArray() }, { "command", "" } },
                 { { "busy", true }, { "label", "Ligando as seções" }, { "selection", "transition" }, { "context", true }, { "options", true } });
            break;
        case 3: {
            if (waitTool(QStringLiteral("transition"))) {
                return;
            }
            const QVariantMap r = result(QStringLiteral("transition"));
            const QVariantList options = optionsOf(r.value("data"));
            check(QStringLiteral("o cerebro devolveu 2 opcoes"), r.value("ok").toBool() && options.size() == 2,
                  r.value("message").toString() + QStringLiteral(" opcoes=") + QString::number(options.size()));
            const QVariantMap first = options.isEmpty() ? QVariantMap() : options.first().toMap();
            const QVariantList ops = first.value("operations").toList();
            check(QStringLiteral("a primeira operacao e insert_measures"), !ops.isEmpty() && ops.first().toMap().value("op").toString() == QLatin1String("insert_measures"),
                  QString::number(ops.size()) + QStringLiteral(" operacoes"));
            if (!ops.isEmpty()) {
                const QVariantMap insert = ops.first().toMap();
                log(QStringLiteral("  insert_measures: apos o compasso ") + insert.value("after_measure").toString() + QStringLiteral(" (posicao ")
                    + insert.value("after_index").toString() + QStringLiteral("), ") + insert.value("count").toString() + QStringLiteral(" compasso(s) em ")
                    + insert.value("time_signature").toString());
            }
            m_autotestMemo[QStringLiteral("opcao")] = first;
            const bool applied = applyOption(first);
            log(QStringLiteral("I2 apos aplicar:     ") + snapshot() + QStringLiteral(" painel: ")
                + m_explanation.left(120).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            check(QStringLiteral("a proposta foi aplicada"), applied, m_explanation);
            check(QStringLiteral("a partitura ganhou 2 compassos"), static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt() + 2);
            check(QStringLiteral("tudo numa unica acao de desfazer"),
                  notation->undoStack()->currentStateIndex() == static_cast<size_t>(m_autotestMemo.value("undo0").toInt() + 1),
                  QString::number(notation->undoStack()->currentStateIndex()));
            log(QStringLiteral("  armadura nos compassos novos (5 e 6)=") + QString::number(keyAt(notation, 4)) + QStringLiteral("/") + QString::number(keyAt(notation, 5))
                + QStringLiteral(" e em B (compasso 7)=") + QString::number(keyAt(notation, 6)));
            check(QStringLiteral("os compassos novos ficaram na armadura de A"), keyAt(notation, 4) == m_autotestMemo.value("chaveA").toInt()
                  && keyAt(notation, 5) == m_autotestMemo.value("chaveA").toInt());
            check(QStringLiteral("B manteve a armadura dele"), keyAt(notation, 6) == m_autotestMemo.value("chaveB").toInt());
            check(QStringLiteral("ha notas vermelhas"), autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")) == false);
            rejectProposal();
        } break;
        case 4:
            log(QStringLiteral("I3 apos rejeitar:    ") + snapshot());
            check(QStringLiteral("Rejeitar tirou os compassos novos e deixou tudo como estava"),
                  static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt() && autotestSnapshot() == m_autotestMemo.value("inicio").toString(),
                  autotestSnapshot());
            check(QStringLiteral("a armadura de B voltou"), keyAt(notation, 4) == m_autotestMemo.value("chaveB").toInt());
            applyOption(m_autotestMemo.value("opcao").toMap());
            break;
        case 5:
            log(QStringLiteral("I4 reaplicada:       ") + snapshot());
            check(QStringLiteral("aplicou de novo (10 compassos)"), static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt() + 2);
            acceptProposal();
            break;
        case 6:
            log(QStringLiteral("I5 aceita:           ") + snapshot());
            check(QStringLiteral("aceitar tirou o vermelho e manteve os compassos"),
                  autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")) && static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt() + 2);
            notation->interaction()->undo();
            break;
        case 7:
            log(QStringLiteral("I6 apos Ctrl+Z:      ") + snapshot());
            check(QStringLiteral("Ctrl+Z tirou os compassos novos"), static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt());
            check(QStringLiteral("a obra voltou ao que era"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), autotestSnapshot());
            m_autotestMemo[QStringLiteral("undo1")] = static_cast<int>(notation->undoStack()->currentStateIndex());
            break;
        case 8: {
            // Propostas ruins: nada pode mudar, e a mensagem sai em português.
            struct Bad {
                QString name;
                QJsonObject op;
            };
            const std::vector<Bad> bads = {
                { QStringLiteral("fórmula diferente (3/4 num compasso 4/4... a ponte sairia na fórmula errada)"),
                  { { "op", "insert_measures" }, { "after_measure", 4 }, { "after_index", 3 }, { "count", 2 }, { "time_signature", "3/4" } } },
                { QStringLiteral("17 compassos"), { { "op", "insert_measures" }, { "after_measure", 4 }, { "after_index", 3 }, { "count", 17 }, { "time_signature", "4/4" } } },
                { QStringLiteral("0 compasso"), { { "op", "insert_measures" }, { "after_measure", 4 }, { "after_index", 3 }, { "count", 0 }, { "time_signature", "4/4" } } },
                { QStringLiteral("depois de um compasso que nao existe"), { { "op", "insert_measures" }, { "after_measure", 99 }, { "count", 2 }, { "time_signature", "4/4" } } },
                { QStringLiteral("sem fórmula de compasso"), { { "op", "insert_measures" }, { "after_measure", 4 }, { "after_index", 3 }, { "count", 2 } } },
            };
            for (const Bad& bad : bads) {
                const size_t undoBefore = notation->undoStack()->currentStateIndex();
                const QString before = autotestSnapshot();
                const bool applied = applyOption(proposal(bad.op).toVariantMap());
                check(QStringLiteral("proposta ruim recusada, nada mudou: ") + bad.name,
                      !applied && autotestSnapshot() == before && notation->undoStack()->currentStateIndex() == undoBefore && !m_hasProposal,
                      QStringLiteral("aplicou=") + yesNo(applied) + QStringLiteral(" ") + autotestSnapshot());
                log(QStringLiteral("    mensagem: ") + m_explanation.left(140).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            }
            // Só com o número do compasso (sem posição), no fim da obra.
            const bool atEnd = applyOption(proposal({ { "op", "insert_measures" }, { "after_measure", 8 }, { "count", 1 }, { "time_signature", "4/4" } }).toVariantMap());
            check(QStringLiteral("insere no fim da obra so com o numero do compasso"), atEnd && static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt() + 1,
                  snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar tira o compasso do fim"), static_cast<int>(score->nmeasures()) == m_autotestMemo.value("compassos0").toInt());
        } break;
        case 9:
            // A partitura muda DEPOIS de as opções serem pedidas: escolher uma opção tem de ser recusado.
            selectMeasures(notation, 2, 3);
            break;
        case 10:
            markTransition(QStringLiteral("a"));
            selectMeasures(notation, 4, 5);
            break;
        case 11:
            markTransition(QStringLiteral("b"));
            call(QStringLiteral("transition"), QStringLiteral("POST"), QStringLiteral("/v1/transition"),
                 { { "bridge_measures", 2 }, { "mode", "inserir" }, { "variantes", 1 }, { "techniques", QJsonArray() }, { "command", "" } },
                 { { "busy", true }, { "selection", "transition" }, { "context", true }, { "options", true } });
            break;
        case 12: {
            if (waitTool(QStringLiteral("transition"))) {
                return;
            }
            const QVariantList options = optionsOf(result(QStringLiteral("transition")).value("data"));
            check(QStringLiteral("opcoes recebidas"), !options.isEmpty());
            Score* s = notation->elements()->msScore();
            std::vector<Note*> notes = notesOf(s->firstSegment(SegmentType::ChordRest), 0, s->nstaves() * VOICES);
            if (!notes.empty()) {   // o compositor edita uma nota enquanto olhava as opções
                notation->interaction()->select({ notes.front() });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);
            }
            const QString before = autotestSnapshot();
            const bool applied = !options.isEmpty() && applyOption(options.first().toMap());
            check(QStringLiteral("opcao pedida antes da edicao e recusada, em portugues"), !applied && autotestSnapshot() == before && m_explanation.contains(QStringLiteral("mudou")), m_explanation);
            notation->interaction()->undo();   // desfaz a nota
            m_autotestMemo[QStringLiteral("inicio2")] = autotestSnapshot();
            // Proposta direta (receita) em andamento: o chat e as outras ações não podem entrar, e uma edição no meio recusa a resposta.
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("recipeApply"), QStringLiteral("POST"), QStringLiteral("/v1/recipes/arpejos-de-harpa/apply"),
                 { { "mode", "editar" }, { "parametros", QJsonObject() }, { "command", "" } },
                 { { "busy", true }, { "label", "Aplicando a receita" }, { "selection", "range" }, { "context", true }, { "apply", "proposal" } });
        } break;
        case 13: {
            check(QStringLiteral("durante a espera o painel esta ocupado (chat e ferramentas juntos)"), workBusy() && m_toolBusy);
            setCommand(QStringLiteral("pedido do chat"));
            sendSelection();
            check(QStringLiteral("o chat nao envia enquanto uma ferramenta espera"), !m_busy && m_explanation.contains(QStringLiteral("outra ação")), m_explanation);
            m_autotestMemo.remove(QStringLiteral("res:outra"));
            callTool(QStringLiteral("outra"), QStringLiteral("GET"), QStringLiteral("/v1/lento?segundos=1"), {}, { { "busy", true } });
            check(QStringLiteral("outra ferramenta longa tambem e recusada"), m_autotestMemo.contains(QStringLiteral("res:outra")) && !result(QStringLiteral("outra")).value("ok").toBool());
            const bool optionApplied = applyOption(QVariantMap());
            check(QStringLiteral("escolher opcao durante a espera e recusado"), !optionApplied);
            Score* s = notation->elements()->msScore();
            std::vector<Note*> notes = notesOf(s->firstSegment(SegmentType::ChordRest), 0, s->nstaves() * VOICES);
            if (!notes.empty()) {   // edição no meio da espera
                notation->interaction()->select({ notes.front() });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);
            }
        } break;
        case 14: {
            if (waitTool(QStringLiteral("recipeApply"))) {
                return;
            }
            const QVariantMap r = result(QStringLiteral("recipeApply"));
            check(QStringLiteral("resposta que chega depois de uma edicao nao e aplicada"), !r.value("ok").toBool() && !m_hasProposal && r.value("message").toString().contains(QStringLiteral("mudou")),
                  r.value("message").toString().left(120));
            notation->interaction()->undo();
            check(QStringLiteral("a partitura ficou como antes (so a edicao do compositor, desfeita)"), autotestSnapshot() == m_autotestMemo.value("inicio2").toString(), autotestSnapshot());
        } break;
        case 15:
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- ferramentas
    // Espera longa: Cancelar, tempo esgotado, uma ação por vez e tarefa em segundo plano. Use com o cérebro de teste
    // (tem /v1/lento?segundos=N).
    if (mode == QLatin1String("ferramentas")) {
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("F0 inicio: tempo limite das acoes longas=") + QString::number(TOOL_TIMEOUT_MS / 1000) + QStringLiteral(" s, do pedido do chat=")
                + QString::number(PROPOSAL_TIMEOUT_MS / 1000) + QStringLiteral(" s"));
            check(QStringLiteral("os tempos limite passam de 90 s"), TOOL_TIMEOUT_MS > 90000 && PROPOSAL_TIMEOUT_MS > 90000);
            connect(this, &AtelierBridge::workBusyChanged, this, [this]() {   // o QML só sabe do que o sinal avisa
                m_autotestMemo[QStringLiteral("avisos")] = m_autotestMemo.value("avisos").toInt() + 1;
                m_autotestMemo[QStringLiteral("ultimo")] = workBusy();
            });
            call(QStringLiteral("lento"), QStringLiteral("GET"), QStringLiteral("/v1/lento?segundos=30"), {},
                 { { "busy", true }, { "label", "Esperando o cérebro" } });
            break;
        case 1:
            check(QStringLiteral("durante a espera aparece 'processando' (toolBusy)"), m_toolBusy, m_toolLabel);
            call(QStringLiteral("outra"), QStringLiteral("GET"), QStringLiteral("/v1/lento?segundos=1"), {}, { { "busy", true } });
            break;
        case 2: {
            const QVariantMap other = result(QStringLiteral("outra"));
            check(QStringLiteral("so uma acao longa por vez"), m_autotestMemo.contains(QStringLiteral("res:outra")) && !other.value("ok").toBool(),
                  other.value("message").toString());
            check(QStringLiteral("uma pergunta rapida continua funcionando durante a espera"), true);
            call(QStringLiteral("rapida"), QStringLiteral("GET"), QStringLiteral("/health"), {}, {});
        } break;
        case 3:
            if (waitTool(QStringLiteral("rapida"))) {
                return;
            }
            check(QStringLiteral("a pergunta rapida respondeu"), result(QStringLiteral("rapida")).value("ok").toBool());
            cancelTool();
            break;
        case 4: {
            if (waitTool(QStringLiteral("lento"))) {
                return;
            }
            const QVariantMap r = result(QStringLiteral("lento"));
            check(QStringLiteral("o QML foi avisado ao ligar e ao desligar o 'ocupado'"), m_autotestMemo.value("avisos").toInt() >= 2 && !m_autotestMemo.value("ultimo").toBool(),
                  QString::number(m_autotestMemo.value("avisos").toInt()));
            check(QStringLiteral("Cancelar para de esperar"), !r.value("ok").toBool() && !m_toolBusy && r.value("message").toString().startsWith(QStringLiteral("Cancelado")),
                  r.value("message").toString());
            call(QStringLiteral("lento2"), QStringLiteral("GET"), QStringLiteral("/v1/lento?segundos=6"), {},
                 { { "busy", true }, { "timeout", 2000 }, { "label", "Esperando" } });
        } break;
        case 5: {
            if (waitTool(QStringLiteral("lento2"))) {
                return;
            }
            const QVariantMap r = result(QStringLiteral("lento2"));
            check(QStringLiteral("tempo esgotado vira uma mensagem clara"), !r.value("ok").toBool() && r.value("message").toString().contains(QStringLiteral("demorou mais de 2 segundos")),
                  r.value("message").toString());
            check(QStringLiteral("depois do tempo esgotado nao fica 'processando'"), !m_toolBusy);
            call(QStringLiteral("rapida2"), QStringLiteral("GET"), QStringLiteral("/v1/lento?segundos=0.2"), {}, { { "busy", true } });
        } break;
        case 6:
            if (waitTool(QStringLiteral("rapida2"))) {
                return;
            }
            check(QStringLiteral("uma acao curta funciona depois"), result(QStringLiteral("rapida2")).value("ok").toBool());
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- compor
    // O que o compositor faz na aba Compor: ligar (preenchendo o espaço entre A e B), harmonia, rearmonizar, receitas,
    // contraponto, versões e revisão. Use com ui_preencher.musicxml (violino e violoncelo; A nos compassos 1 a 4, vão nos
    // compassos 5 e 6, B nos compassos 7 a 10) e o cérebro de teste.
    if (mode == QLatin1String("compor")) {
        Score* score = notation->elements()->msScore();
        const auto data = [&result](const QString& key) { return result(key).value("data").toMap(); };
        const auto list = [&result](const QString& key) { return result(key).value("data").toList(); };
        const auto isOk = [&result](const QString& key) { return result(key).value("ok").toBool(); };
        const auto sumOf = [](const QString& snap) {
            static const QRegularExpression re(QStringLiteral("somaDasAlturas=(\\d+)"));
            const QRegularExpressionMatch m = re.match(snap);
            return m.hasMatch() ? m.captured(1) : QString();
        };
        const auto firstNoteUp = [&notation]() {
            Score* s = notation->elements()->msScore();
            std::vector<Note*> notes = notesOf(s->firstSegment(SegmentType::ChordRest), 0, s->nstaves() * VOICES);
            if (!notes.empty()) {
                notation->interaction()->select({ notes.front() });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);
            }
        };
        const QJsonObject noBody;
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("C0 inicio:           ") + snapshot());
            m_autotestMemo[QStringLiteral("inicio")] = autotestSnapshot();
            selectMeasures(notation, 2, 3);
            break;
        case 1:
            markTransition(QStringLiteral("a"));
            selectMeasures(notation, 6, 7);
            break;
        case 2:
            markTransition(QStringLiteral("b"));
            check(QStringLiteral("ha 2 compassos entre A e B"), m_marks.value("gap").toInt() == 2, QString::number(m_marks.value("gap").toInt()));
            call(QStringLiteral("transition"), QStringLiteral("POST"), QStringLiteral("/v1/transition"),
                 { { "bridge_measures", 2 }, { "mode", "preencher" }, { "variantes", 2 }, { "techniques", QJsonArray() }, { "command", "" } },
                 { { "busy", true }, { "label", "Escrevendo a ponte" }, { "selection", "transition" }, { "context", true }, { "options", true } });
            break;
        case 3: {
            if (waitTool(QStringLiteral("transition"))) {
                return;
            }
            const QVariantList options = data(QStringLiteral("transition")).value("opcoes").toList();
            check(QStringLiteral("ligar (preencher): 2 opcoes e a analise"), isOk(QStringLiteral("transition")) && options.size() == 2
                  && !data(QStringLiteral("transition")).value("analise").toMap().isEmpty(), result(QStringLiteral("transition")).value("message").toString());
            const QVariantList ops = options.isEmpty() ? QVariantList() : options.first().toMap().value("operations").toList();
            bool hasInsert = false;
            for (const QVariant& op : ops) {
                hasInsert = hasInsert || op.toMap().value("op").toString() == QLatin1String("insert_measures");
            }
            check(QStringLiteral("preencher nao insere compassos"), !ops.isEmpty() && !hasInsert);
            const bool applied = !options.isEmpty() && applyOption(options.first().toMap());
            check(QStringLiteral("a ponte entrou em vermelho no vao"), applied && static_cast<int>(score->nmeasures()) == 10
                  && !autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")), snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar deixa como estava"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
            call(QStringLiteral("techniques"), QStringLiteral("GET"), QStringLiteral("/v1/transition/techniques"), noBody, {});
            call(QStringLiteral("styles"), QStringLiteral("GET"), QStringLiteral("/v1/harmony/styles"), noBody, {});
            call(QStringLiteral("kinds"), QStringLiteral("GET"), QStringLiteral("/v1/counterpoint/kinds"), noBody, {});
        } break;
        case 4:
            if (waitTool(QStringLiteral("techniques")) || waitTool(QStringLiteral("styles")) || waitTool(QStringLiteral("kinds"))) {
                return;
            }
            check(QStringLiteral("listas de tecnicas, estilos e tipos de contraponto"),
                  list(QStringLiteral("techniques")).size() >= 9 && data(QStringLiteral("styles")).value("estilos").toList().size() >= 8 && list(QStringLiteral("kinds")).size() >= 11);
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("analyze"), QStringLiteral("POST"), QStringLiteral("/v1/harmony/analyze"), { { "tonalidade", "" }, { "explain", false } },
                 { { "busy", true }, { "selection", "all" }, { "context", true } });
            break;
        case 5:
            if (waitTool(QStringLiteral("analyze"))) {
                return;
            }
            check(QStringLiteral("analisar: tonalidade e resumo"), isOk(QStringLiteral("analyze")) && !data(QStringLiteral("analyze")).value("tonalidade").toString().isEmpty()
                  && !data(QStringLiteral("analyze")).value("resumo").toString().isEmpty(), result(QStringLiteral("analyze")).value("message").toString());
            log(QStringLiteral("  tonalidade: ") + data(QStringLiteral("analyze")).value("tonalidade").toString());
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("next"), QStringLiteral("POST"), QStringLiteral("/v1/harmony/next"), { { "measures", 4 }, { "options", 3 }, { "estilo", "" }, { "command", "" }, { "tonalidade", "" } },
                 { { "busy", true }, { "selection", "range" }, { "context", true } });
            break;
        case 6:
            if (waitTool(QStringLiteral("next"))) {
                return;
            }
            check(QStringLiteral("proximos acordes: 3 opcoes"), isOk(QStringLiteral("next")) && data(QStringLiteral("next")).value("opcoes").toList().size() == 3,
                  result(QStringLiteral("next")).value("message").toString());
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("reharmonize"), QStringLiteral("POST"), QStringLiteral("/v1/harmony/reharmonize"),
                 { { "estilo", "" }, { "tratamento", "" }, { "command", "" }, { "melody_part", "p0" }, { "variantes", 1 } },
                 { { "busy", true }, { "selection", "range" }, { "context", true }, { "options", true } });
            break;
        case 7: {
            if (waitTool(QStringLiteral("reharmonize"))) {
                return;
            }
            const QVariantList options = data(QStringLiteral("reharmonize")).value("opcoes").toList();
            check(QStringLiteral("rearmonizar: uma opcao"), isOk(QStringLiteral("reharmonize")) && options.size() == 1, result(QStringLiteral("reharmonize")).value("message").toString());
            const bool applied = !options.isEmpty() && applyOption(options.first().toMap());
            check(QStringLiteral("a rearmonizacao entrou em vermelho"), applied && !autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")), snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar deixa como estava"), autotestSnapshot() == m_autotestMemo.value("inicio").toString());
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("recipes"), QStringLiteral("GET"), QStringLiteral("/v1/recipes"), noBody, {});
        } break;
        case 8: {
            if (waitTool(QStringLiteral("recipes"))) {
                return;
            }
            const QVariantList recipes = data(QStringLiteral("recipes")).value("receitas").toList();
            check(QStringLiteral("receitas prontas na lista"), recipes.size() >= 10, QString::number(recipes.size()));
            const QString id = recipes.isEmpty() ? QString() : recipes.first().toMap().value("id").toString();
            log(QStringLiteral("  aplicando a receita: ") + id);
            call(QStringLiteral("recipeApply"), QStringLiteral("POST"), QStringLiteral("/v1/recipes/") + id + QStringLiteral("/apply"),
                 { { "mode", "editar" }, { "parametros", QJsonObject() }, { "command", "" } },
                 { { "busy", true }, { "selection", "range" }, { "context", true }, { "formation", true }, { "apply", "proposal" } });
        } break;
        case 9:
            if (waitTool(QStringLiteral("recipeApply"))) {
                return;
            }
            check(QStringLiteral("a receita entrou em vermelho (proposta aplicada pela ponte)"), isOk(QStringLiteral("recipeApply")) && m_hasProposal
                  && !autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")), result(QStringLiteral("recipeApply")).value("message").toString().left(200));
            rejectProposal();
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("recipeDescribe"), QStringLiteral("POST"), QStringLiteral("/v1/recipes/describe"), { { "nome", "" } },
                 { { "busy", true }, { "selection", "range" }, { "context", true } });
            break;
        case 10: {
            if (waitTool(QStringLiteral("recipeDescribe"))) {
                return;
            }
            QVariantMap draft = data(QStringLiteral("recipeDescribe"));
            check(QStringLiteral("descrever o trecho devolve um rascunho de receita"), isOk(QStringLiteral("recipeDescribe")) && !draft.value("id").toString().isEmpty(),
                  result(QStringLiteral("recipeDescribe")).value("message").toString());
            draft.remove(QStringLiteral("origem"));
            draft.remove(QStringLiteral("salva"));
            m_autotestMemo[QStringLiteral("receitaId")] = draft.value("id");
            call(QStringLiteral("recipeSave"), QStringLiteral("PUT"), QStringLiteral("/v1/recipes/") + draft.value("id").toString(), QJsonObject::fromVariantMap(draft), {});
        } break;
        case 11:
            if (waitTool(QStringLiteral("recipeSave"))) {
                return;
            }
            check(QStringLiteral("guardar a receita"), isOk(QStringLiteral("recipeSave")), result(QStringLiteral("recipeSave")).value("message").toString());
            call(QStringLiteral("recipes"), QStringLiteral("GET"), QStringLiteral("/v1/recipes"), noBody, {});
            break;
        case 12: {
            if (waitTool(QStringLiteral("recipes"))) {
                return;
            }
            bool found = false;
            for (const QVariant& r : data(QStringLiteral("recipes")).value("receitas").toList()) {
                found = found || (r.toMap().value("id") == m_autotestMemo.value("receitaId") && r.toMap().value("origem").toString() == QLatin1String("minha"));
            }
            check(QStringLiteral("a receita guardada aparece como 'minha'"), found);
            call(QStringLiteral("recipeDelete"), QStringLiteral("DELETE"), QStringLiteral("/v1/recipes/") + m_autotestMemo.value("receitaId").toString(), noBody, {});
        } break;
        case 13:
            if (waitTool(QStringLiteral("recipeDelete"))) {
                return;
            }
            check(QStringLiteral("apagar a receita"), isOk(QStringLiteral("recipeDelete")), result(QStringLiteral("recipeDelete")).value("message").toString());
            selectMeasures(notation, 0, 3);
            call(QStringLiteral("counterpoint"), QStringLiteral("POST"), QStringLiteral("/v1/counterpoint"),
                 { { "kind", "contramelodia" }, { "instrument", "flute" }, { "target_part", "" }, { "details", "" }, { "command", "" }, { "variantes", 1 } },
                 { { "busy", true }, { "selection", "range" }, { "context", true }, { "options", true } });
            break;
        case 14: {
            if (waitTool(QStringLiteral("counterpoint"))) {
                return;
            }
            const QVariantList options = data(QStringLiteral("counterpoint")).value("opcoes").toList();
            check(QStringLiteral("contraponto: uma opcao"), isOk(QStringLiteral("counterpoint")) && options.size() == 1, result(QStringLiteral("counterpoint")).value("message").toString());
            const int parts = static_cast<int>(score->parts().size());
            const bool applied = !options.isEmpty() && applyOption(options.first().toMap());
            check(QStringLiteral("a voz nova entrou numa pauta nova"), applied && static_cast<int>(score->parts().size()) == parts + 1, snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar tira a pauta nova"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
            call(QStringLiteral("versionSave"), QStringLiteral("POST"), QStringLiteral("/v1/versions"),
                 { { "work_id", m_workId }, { "name", "Antes de mexer" }, { "branch", "principal" }, { "note", "teste" } }, { { "selection", "all" } });
        } break;
        case 15:
            if (waitTool(QStringLiteral("versionSave"))) {
                return;
            }
            check(QStringLiteral("guardar uma versao"), isOk(QStringLiteral("versionSave")), result(QStringLiteral("versionSave")).value("message").toString());
            call(QStringLiteral("versions"), QStringLiteral("GET"), QStringLiteral("/v1/versions?work=") + encoded(m_workId), noBody, {});
            break;
        case 16: {
            if (waitTool(QStringLiteral("versions"))) {
                return;
            }
            const QVariantList versions = data(QStringLiteral("versions")).value("versoes").toList();
            check(QStringLiteral("a lista de versoes tem a nova"), versions.size() == 1, QString::number(versions.size()));
            if (versions.isEmpty()) {
                finish();
                return;
            }
            const QVariantMap v = versions.first().toMap();
            m_autotestMemo[QStringLiteral("versao")] = v;
            firstNoteUp();   // muda uma nota depois da foto
            QVariantList parts;
            for (const QVariant& t : v.value("tokens").toList()) {
                if (!t.toString().isEmpty()) {
                    parts.append(t);
                }
            }
            call(QStringLiteral("versionCompare"), QStringLiteral("POST"), QStringLiteral("/v1/versions/compare"),
                 { { "work_id", m_workId }, { "a", v.value("id").toString() }, { "so_diferencas", true } },
                 { { "selection", "region" }, { "selectionField", "atual" }, { "first", v.value("start_index") }, { "last", v.value("end_index") }, { "parts", parts } });
        } break;
        case 17: {
            if (waitTool(QStringLiteral("versionCompare"))) {
                return;
            }
            check(QStringLiteral("comparar com agora acha a nota que mudou"), isOk(QStringLiteral("versionCompare")) && !data(QStringLiteral("versionCompare")).value("iguais").toBool()
                  && !data(QStringLiteral("versionCompare")).value("resumo").toList().isEmpty(), result(QStringLiteral("versionCompare")).value("message").toString());
            log(QStringLiteral("  resumo: ") + data(QStringLiteral("versionCompare")).value("resumo").toStringList().join(QStringLiteral(" | ")));
            const QVariantMap v = m_autotestMemo.value("versao").toMap();
            QVariantList parts;
            for (const QVariant& t : v.value("tokens").toList()) {
                if (!t.toString().isEmpty()) {
                    parts.append(t);
                }
            }
            call(QStringLiteral("versionRestore"), QStringLiteral("POST"), QStringLiteral("/v1/versions/restore"), { { "work_id", m_workId }, { "id", v.value("id").toString() } },
                 { { "busy", true }, { "selection", "region" }, { "selectionField", "foto_antes" }, { "first", v.value("start_index") }, { "last", v.value("end_index") },
                   { "parts", parts }, { "apply", "proposal" } });
        } break;
        case 18:
            if (waitTool(QStringLiteral("versionRestore"))) {
                return;
            }
            check(QStringLiteral("restaurar volta a proposta em vermelho"), isOk(QStringLiteral("versionRestore")) && m_hasProposal, result(QStringLiteral("versionRestore")).value("message").toString().left(200));
            acceptProposal();
            check(QStringLiteral("depois de restaurar, as notas voltam ao que eram"), sumOf(autotestSnapshot()) == sumOf(m_autotestMemo.value("inicio").toString()),
                  autotestSnapshot() + QStringLiteral(" esperado ") + sumOf(m_autotestMemo.value("inicio").toString()));
            call(QStringLiteral("versions"), QStringLiteral("GET"), QStringLiteral("/v1/versions?work=") + encoded(m_workId), noBody, {});
            break;
        case 19: {
            if (waitTool(QStringLiteral("versions"))) {
                return;
            }
            const QVariantList versions = data(QStringLiteral("versions")).value("versoes").toList();
            check(QStringLiteral("restaurar guardou uma foto de seguranca (2 versoes)"), versions.size() == 2, QString::number(versions.size()));
            call(QStringLiteral("versionDelete"), QStringLiteral("DELETE"),
                 QStringLiteral("/v1/versions/") + m_autotestMemo.value("versao").toMap().value("id").toString() + QStringLiteral("?work=") + encoded(m_workId), noBody, {});
        } break;
        case 20:
            if (waitTool(QStringLiteral("versionDelete"))) {
                return;
            }
            check(QStringLiteral("apagar a versao"), isOk(QStringLiteral("versionDelete")), result(QStringLiteral("versionDelete")).value("message").toString());
            call(QStringLiteral("review"), QStringLiteral("POST"), QStringLiteral("/v1/review"), { { "foco", "" }, { "checagens", true } },
                 { { "busy", true }, { "selection", "all" }, { "context", true } });
            break;
        case 21: {
            if (waitTool(QStringLiteral("review"))) {
                return;
            }
            const QVariantList comments = data(QStringLiteral("review")).value("comentarios").toList();
            check(QStringLiteral("revisar: comentarios da IA"), isOk(QStringLiteral("review")) && comments.size() >= 2, QString::number(comments.size()) + QStringLiteral(" ") + result(QStringLiteral("review")).value("message").toString());
            check(QStringLiteral("revisar nunca muda a partitura"), !m_hasProposal);
            QString suggestion;
            for (const QVariant& c : comments) {
                if (!c.toMap().value("sugestao").toString().isEmpty()) {
                    suggestion = c.toMap().value("sugestao").toString();
                    break;
                }
            }
            sendCommandToChat(suggestion, QStringLiteral("editar"));
            check(QStringLiteral("Corrigir poe o pedido no chat, no modo Editar"), m_command == suggestion && m_mode == MODE_EDIT && !suggestion.isEmpty(), m_command);
            setMode(MODE_ORCHESTRATE);
            setCommand(QString());
            selectMeasuresByNumber(1, 2);
            check(QStringLiteral("o botao 'ir para os compassos' seleciona"), selectionText().contains(QStringLiteral("1 a 2")), selectionText());
        } break;
        case 22:
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- biblioteca
    // O que o compositor faz na aba Biblioteca: escolher a pasta, ler os livros (tarefa em segundo plano com andamento),
    // procurar com citação, mandar a obra, gerar e editar o guia, escrever e aprovar regras e cuidar do gosto.
    // Use com o cérebro de teste e ATELIER_AUTOTEST_BIBLIOTECA (pasta com Livros\ e Partituras\).
    if (mode == QLatin1String("biblioteca")) {
        const auto data = [&result](const QString& key) { return result(key).value("data").toMap(); };
        const auto isOk = [&result](const QString& key) { return result(key).value("ok").toBool(); };
        const auto message = [&result](const QString& key) { return result(key).value("message").toString(); };
        const QJsonObject noBody;
        const auto startJobAndForget = [this](const QString& path, const QVariantMap& body) {
            m_autotestMemo.remove(QStringLiteral("res:job"));
            startJob(path, body);
        };
        switch (m_autotestStep++) {
        case 0: {
            const QString folder = qEnvironmentVariable("ATELIER_AUTOTEST_BIBLIOTECA");
            log(QStringLiteral("B0 pasta da biblioteca: ") + folder);
            m_autotestMemo.remove(QStringLiteral("res:pasta"));
            setLibraryFolder(folder);
        } break;
        case 1:
            if (waitTool(QStringLiteral("pasta"))) {
                return;
            }
            check(QStringLiteral("escolher a pasta da biblioteca"), isOk(QStringLiteral("pasta")) && !m_libraryFolder.isEmpty(), message(QStringLiteral("pasta")));
            startJobAndForget(QStringLiteral("/v1/library/index"), {});
            break;
        case 2:
            check(QStringLiteral("durante a leitura aparece 'processando' com Cancelar"), m_toolBusy || m_autotestMemo.contains(QStringLiteral("res:job")), m_toolLabel);
            break;
        case 3: {
            if (waitTool(QStringLiteral("job"))) {
                return;
            }
            const QVariantMap result_ = data(QStringLiteral("job")).value("resultado").toMap();
            check(QStringLiteral("ler a biblioteca: livro e partitura novos"), isOk(QStringLiteral("job")) && result_.value("novas").toInt() >= 2, message(QStringLiteral("job"))
                  + QStringLiteral(" novas=") + result_.value("novas").toString());
            check(QStringLiteral("o painel nao fica 'processando' depois"), !m_toolBusy);
            log(QStringLiteral("  andamento visto pela ponte: feito=") + m_libraryJob.value("feito").toString() + QStringLiteral(" total=") + m_libraryJob.value("total").toString());
            call(QStringLiteral("library"), QStringLiteral("GET"), QStringLiteral("/v1/library"), noBody, {});
        } break;
        case 4: {
            if (waitTool(QStringLiteral("library"))) {
                return;
            }
            const QVariantMap counts = data(QStringLiteral("library")).value("contagem").toMap();
            check(QStringLiteral("a lista mostra 1 livro, 1 partitura e os trechos"), counts.value("livro").toInt() == 1 && counts.value("partitura").toInt() == 1 && counts.value("trechos").toInt() > 0,
                  QString::number(counts.value("livro").toInt()) + QStringLiteral("/") + QString::number(counts.value("partitura").toInt()) + QStringLiteral("/") + QString::number(counts.value("trechos").toInt()));
            call(QStringLiteral("search"), QStringLiteral("GET"), QStringLiteral("/v1/library/search?q=") + encoded(QStringLiteral("violinos dobram")) + QStringLiteral("&limite=8"), noBody, {});
        } break;
        case 5: {
            if (waitTool(QStringLiteral("search"))) {
                return;
            }
            const QVariantList hits = data(QStringLiteral("search")).value("resultados").toList();
            check(QStringLiteral("procurar devolve trechos com citacao"), isOk(QStringLiteral("search")) && !hits.isEmpty() && !hits.first().toMap().value("citacao").toString().isEmpty(), message(QStringLiteral("search")));
            if (!hits.isEmpty()) {
                log(QStringLiteral("  primeira citacao: ") + hits.first().toMap().value("citacao").toString());
            }
            call(QStringLiteral("own"), QStringLiteral("POST"), QStringLiteral("/v1/library/own"), { { "work_id", m_workId }, { "title", "Obra de teste" } },
                 { { "busy", true }, { "label", "Guardando a obra" }, { "musicxml", true } });
        } break;
        case 6:
            if (waitTool(QStringLiteral("own"))) {
                return;
            }
            check(QStringLiteral("mandar a obra aberta para a biblioteca"), isOk(QStringLiteral("own")), message(QStringLiteral("own")));
            startJobAndForget(QStringLiteral("/v1/library/guide/generate"), { { "assuntos", QVariantList { QStringLiteral("cordas") } } });
            break;
        case 7:
            cancelTool();   // o cérebro de teste demora 3 s por resposta da IA: ainda está escrevendo o guia
            break;
        case 8: {
            if (waitTool(QStringLiteral("job"))) {
                return;
            }
            check(QStringLiteral("Cancelar para de esperar a tarefa"), !isOk(QStringLiteral("job")) && message(QStringLiteral("job")).startsWith(QStringLiteral("Parei de esperar")) && !m_toolBusy,
                  message(QStringLiteral("job")));
            call(QStringLiteral("jobpeek"), QStringLiteral("GET"), QStringLiteral("/v1/library/job"), noBody, {});
        } break;
        case 9:
            if (waitTool(QStringLiteral("jobpeek"))) {
                return;
            }
            // O cérebro termina sozinho; espera para a próxima tarefa não ser recusada ("já há uma tarefa").
            if (data(QStringLiteral("jobpeek")).value("rodando").toBool() && m_autotestMemo.value("espera").toInt() < 40) {
                m_autotestMemo[QStringLiteral("espera")] = m_autotestMemo.value("espera").toInt() + 1;
                call(QStringLiteral("jobpeek"), QStringLiteral("GET"), QStringLiteral("/v1/library/job"), noBody, {});
                m_autotestStep -= 1;
                return;
            }
            check(QStringLiteral("a tarefa que ficou para tras acabou sozinha no cerebro"), !data(QStringLiteral("jobpeek")).value("rodando").toBool());
            startJobAndForget(QStringLiteral("/v1/library/guide/generate"), { { "assuntos", QVariantList { QStringLiteral("cordas") } } });
            break;
        case 10:
            if (waitTool(QStringLiteral("job"))) {
                return;
            }
            check(QStringLiteral("gerar o guia de cordas"), isOk(QStringLiteral("job")) && !data(QStringLiteral("job")).value("resultado").toMap().value("gerados").toList().isEmpty(), message(QStringLiteral("job")));
            call(QStringLiteral("guide"), QStringLiteral("GET"), QStringLiteral("/v1/library/guide"), noBody, {});
            break;
        case 11: {
            if (waitTool(QStringLiteral("guide"))) {
                return;
            }
            bool exists = false;
            for (const QVariant& g : data(QStringLiteral("guide")).value("assuntos").toList()) {
                exists = exists || (g.toMap().value("id").toString() == QLatin1String("cordas") && g.toMap().value("existe").toBool());
            }
            check(QStringLiteral("o guia de cordas aparece como gerado, com estimativa de custo"), exists && !data(QStringLiteral("guide")).value("estimativa").toMap().isEmpty());
            call(QStringLiteral("guideRead"), QStringLiteral("GET"), QStringLiteral("/v1/library/guide/cordas"), noBody, {});
        } break;
        case 12: {
            if (waitTool(QStringLiteral("guideRead"))) {
                return;
            }
            const QString text = data(QStringLiteral("guideRead")).value("texto").toString();
            check(QStringLiteral("ver o guia: as regras vem com a citacao do livro"), text.contains(QStringLiteral("Violinos")) && text.contains(QStringLiteral("p.")), text.left(160));
            call(QStringLiteral("guideSave"), QStringLiteral("PUT"), QStringLiteral("/v1/library/guide/cordas"), { { "texto", text + "- Regra minha: sempre divisi nos finais.\n" } }, {});
        } break;
        case 13:
            if (waitTool(QStringLiteral("guideSave"))) {
                return;
            }
            check(QStringLiteral("editar o guia"), isOk(QStringLiteral("guideSave")), message(QStringLiteral("guideSave")));
            call(QStringLiteral("guideDelete"), QStringLiteral("DELETE"), QStringLiteral("/v1/library/guide/cordas"), noBody, {});
            break;
        case 14:
            if (waitTool(QStringLiteral("guideDelete"))) {
                return;
            }
            check(QStringLiteral("apagar o guia"), isOk(QStringLiteral("guideDelete")), message(QStringLiteral("guideDelete")));
            call(QStringLiteral("ruleInterpret"), QStringLiteral("POST"), QStringLiteral("/v1/library/rules/interpret"), { { "texto", "trompetes não passam do Sol5" } },
                 { { "busy", true }, { "label", "Entendendo a regra" } });
            break;
        case 15: {
            if (waitTool(QStringLiteral("ruleInterpret"))) {
                return;
            }
            const QVariantMap interp = data(QStringLiteral("ruleInterpret"));
            check(QStringLiteral("entender a regra: mostra o que vai conferir"), isOk(QStringLiteral("ruleInterpret")) && !interp.value("verificacao").isNull() && !interp.value("descricao").toString().isEmpty(), message(QStringLiteral("ruleInterpret")));
            log(QStringLiteral("  descricao: ") + interp.value("descricao").toString());
            call(QStringLiteral("ruleCreate"), QStringLiteral("POST"), QStringLiteral("/v1/library/rules"),
                 { { "texto", "trompetes não passam do Sol5" }, { "perfil", "orquestra" }, { "verificacao", QJsonObject::fromVariantMap(interp.value("verificacao").toMap()) } }, {});
        } break;
        case 16:
            if (waitTool(QStringLiteral("ruleCreate"))) {
                return;
            }
            check(QStringLiteral("guardar a regra (nasce aprovada)"), isOk(QStringLiteral("ruleCreate")) && data(QStringLiteral("ruleCreate")).value("estado").toString() == QLatin1String("aprovada"), message(QStringLiteral("ruleCreate")));
            call(QStringLiteral("ruleSuggest"), QStringLiteral("POST"), QStringLiteral("/v1/library/rules/suggest"), { { "assunto", "cordas" } }, { { "busy", true }, { "label", "Procurando regras" } });
            break;
        case 17: {
            if (waitTool(QStringLiteral("ruleSuggest"))) {
                return;
            }
            const QVariantList created = data(QStringLiteral("ruleSuggest")).value("criadas").toList();
            check(QStringLiteral("sugerir regras dos livros: todas nascem sugeridas"), isOk(QStringLiteral("ruleSuggest")) && !created.isEmpty() && created.first().toMap().value("estado").toString() == QLatin1String("sugerida"),
                  message(QStringLiteral("ruleSuggest")));
            if (!created.isEmpty()) {
                m_autotestMemo[QStringLiteral("regra")] = created.first().toMap().value("id");
                log(QStringLiteral("  fonte: ") + created.first().toMap().value("citacao").toString());
                call(QStringLiteral("ruleAct"), QStringLiteral("POST"), QStringLiteral("/v1/library/rules/") + created.first().toMap().value("id").toString() + QStringLiteral("/approve"), noBody, {});
            }
        } break;
        case 18:
            if (waitTool(QStringLiteral("ruleAct"))) {
                return;
            }
            check(QStringLiteral("aprovar uma regra sugerida"), isOk(QStringLiteral("ruleAct")) && data(QStringLiteral("ruleAct")).value("estado").toString() == QLatin1String("aprovada"), message(QStringLiteral("ruleAct")));
            call(QStringLiteral("ruleAct"), QStringLiteral("PUT"), QStringLiteral("/v1/library/rules/") + m_autotestMemo.value("regra").toString(), { { "texto", "Trompetes não passam do Sol5 (editada)." } }, {});
            break;
        case 19:
            if (waitTool(QStringLiteral("ruleAct"))) {
                return;
            }
            check(QStringLiteral("editar o texto de uma regra"), isOk(QStringLiteral("ruleAct")) && data(QStringLiteral("ruleAct")).value("texto").toString().contains(QStringLiteral("editada")), message(QStringLiteral("ruleAct")));
            call(QStringLiteral("ruleAct"), QStringLiteral("POST"), QStringLiteral("/v1/library/rules/") + m_autotestMemo.value("regra").toString() + QStringLiteral("/reject"), noBody, {});
            break;
        case 20:
            if (waitTool(QStringLiteral("ruleAct"))) {
                return;
            }
            check(QStringLiteral("recusar uma regra"), isOk(QStringLiteral("ruleAct")) && data(QStringLiteral("ruleAct")).value("estado").toString() == QLatin1String("recusada"), message(QStringLiteral("ruleAct")));
            call(QStringLiteral("ruleAct"), QStringLiteral("DELETE"), QStringLiteral("/v1/library/rules/") + m_autotestMemo.value("regra").toString(), noBody, {});
            break;
        case 21:
            if (waitTool(QStringLiteral("ruleAct"))) {
                return;
            }
            check(QStringLiteral("apagar uma regra"), isOk(QStringLiteral("ruleAct")), message(QStringLiteral("ruleAct")));
            call(QStringLiteral("tasteAct"), QStringLiteral("POST"), QStringLiteral("/v1/taste/items"), { { "texto", "Prefiro violas dobrando a melodia." } }, {});
            break;
        case 22:
            if (waitTool(QStringLiteral("tasteAct"))) {
                return;
            }
            check(QStringLiteral("acrescentar uma preferencia ao gosto"), isOk(QStringLiteral("tasteAct")) && data(QStringLiteral("tasteAct")).value("origem").toString() == QLatin1String("manual"), message(QStringLiteral("tasteAct")));
            m_autotestMemo[QStringLiteral("item")] = data(QStringLiteral("tasteAct")).value("id");
            call(QStringLiteral("tasteAct"), QStringLiteral("PUT"), QStringLiteral("/v1/taste/items/") + m_autotestMemo.value("item").toString(), { { "ativo", false } }, {});
            break;
        case 23:
            if (waitTool(QStringLiteral("tasteAct"))) {
                return;
            }
            check(QStringLiteral("desligar uma preferencia"), isOk(QStringLiteral("tasteAct")) && !data(QStringLiteral("tasteAct")).value("ativo").toBool(), message(QStringLiteral("tasteAct")));
            call(QStringLiteral("tasteAct"), QStringLiteral("PUT"), QStringLiteral("/v1/taste/items/") + m_autotestMemo.value("item").toString(), { { "texto", "Prefiro violas dobrando a melodia, sem violoncelos." } }, {});
            break;
        case 24:
            if (waitTool(QStringLiteral("tasteAct"))) {
                return;
            }
            check(QStringLiteral("editar uma preferencia"), isOk(QStringLiteral("tasteAct")) && data(QStringLiteral("tasteAct")).value("texto").toString().contains(QStringLiteral("sem violoncelos")), message(QStringLiteral("tasteAct")));
            call(QStringLiteral("taste"), QStringLiteral("GET"), QStringLiteral("/v1/taste"), noBody, {});
            break;
        case 25:
            if (waitTool(QStringLiteral("taste"))) {
                return;
            }
            check(QStringLiteral("a lista do gosto tem o item"), isOk(QStringLiteral("taste")) && data(QStringLiteral("taste")).value("itens").toList().size() == 1);
            call(QStringLiteral("tasteSummarize"), QStringLiteral("POST"), QStringLiteral("/v1/taste/summarize"), noBody, { { "busy", true }, { "label", "Resumindo" } });
            break;
        case 26:
            if (waitTool(QStringLiteral("tasteSummarize"))) {
                return;
            }
            check(QStringLiteral("resumir sem correcoes suficientes explica em portugues"), !isOk(QStringLiteral("tasteSummarize")) && message(QStringLiteral("tasteSummarize")).contains(QStringLiteral("poucas")),
                  message(QStringLiteral("tasteSummarize")));
            call(QStringLiteral("tasteAct"), QStringLiteral("DELETE"), QStringLiteral("/v1/taste/items/") + m_autotestMemo.value("item").toString(), noBody, {});
            break;
        case 27:
            if (waitTool(QStringLiteral("tasteAct"))) {
                return;
            }
            check(QStringLiteral("apagar uma preferencia"), isOk(QStringLiteral("tasteAct")), message(QStringLiteral("tasteAct")));
            m_autotestMemo.remove(QStringLiteral("res:pasta"));
            setLibraryFolder(QString());
            break;
        case 28:
            if (waitTool(QStringLiteral("pasta"))) {
                return;
            }
            check(QStringLiteral("tirar a pasta da biblioteca"), isOk(QStringLiteral("pasta")) && m_libraryFolder.isEmpty(), message(QStringLiteral("pasta")));
            setLibraryFolder(qEnvironmentVariable("ATELIER_AUTOTEST_BIBLIOTECA"));   // deixa a pasta escolhida para a captura de tela
            break;
        case 29:
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- voz
    // O que o compositor faz na aba Voz: acordes do texto num piano novo (duas pautas), no piano que já existe (duas pautas)
    // e numa pauta de uma só; melodia de um áudio; áudio com um pedido; acordes de um áudio e de uma foto; mapa da peça.
    // Use com ui_voz.musicxml (piano de duas pautas e violino, 4 compassos), a pasta ATELIER_AUTOTEST_VOZ (melodia.wav,
    // acordes.wav e cifra.png) e o cérebro de teste.
    if (mode == QLatin1String("voz")) {
        Score* score = notation->elements()->msScore();
        const auto data = [&result](const QString& key) { return result(key).value("data").toMap(); };
        const auto isOk = [&result](const QString& key) { return result(key).value("ok").toBool(); };
        const auto message = [&result](const QString& key) { return result(key).value("message").toString(); };
        const QString folder = qEnvironmentVariable("ATELIER_AUTOTEST_VOZ");
        const auto file = [&folder](const QString& name) { return QDir::toNativeSeparators(folder + QStringLiteral("/") + name); };
        const auto staves = [&score]() { return static_cast<int>(score->nstaves()); };
        const auto opKinds = [](const QVariantMap& proposal) {
            QStringList kinds;
            for (const QVariant& op : proposal.value("operations").toList()) {
                kinds.append(op.toMap().value("op").toString());
            }
            return kinds.join(QStringLiteral(","));
        };
        const auto partsInOp = [](const QVariantMap& proposal) {
            // quantas pautas (<part id=...>) tem o MusicXML da última troca de compassos
            int n = 0;
            for (const QVariant& op : proposal.value("operations").toList()) {
                if (op.toMap().value("op").toString() == QLatin1String("replace_region")) {
                    n = op.toMap().value("musicxml").toString().count(QStringLiteral("<part id="));
                }
            }
            return n;
        };
        const auto selectPart = [&notation](int partIdx, int firstIdx, int lastIdx) {
            Score* s = notation->elements()->msScore();
            Part* part = s->parts()[partIdx];
            Measure* first = s->crMeasure(firstIdx);
            Measure* last = s->crMeasure(lastIdx);
            const staff_idx_t firstStaff = part->staves().front()->idx();
            const staff_idx_t lastStaff = part->staves().back()->idx();
            EngravingItem* a = first->first(SegmentType::ChordRest)->element(staff2track(firstStaff));
            EngravingItem* b = last->first(SegmentType::ChordRest)->element(staff2track(lastStaff));
            if (a && b && a->isChordRest() && b->isChordRest()) {
                notation->interaction()->select({ toChordRest(a) }, SelectType::SINGLE, firstStaff);
                notation->interaction()->select({ toChordRest(b) }, SelectType::RANGE, lastStaff);
            }
        };
        const QJsonObject noBody;
        const QString chordsText = QStringLiteral("Cmaj7 | Am9 | Fm6 | G13sus4");
        const auto chordsBody = [this, &chordsText](const QJsonObject& target) {
            return QJsonObject { { "text", chordsText }, { "spoken", false }, { "time_signature", "4/4" }, { "key_fifths", 0 }, { "target", target },
                                 { "work_id", m_workId }, { "save_idea", false }, { "with_symbols", true } };
        };
        const QVariantMap applyOpts { { "busy", true }, { "label", "Escrevendo" }, { "context", true }, { "apply", "proposal" } };
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("V0 inicio:           ") + snapshot() + QStringLiteral(" pautasDoMuseScore=") + QString::number(staves()));
            m_autotestMemo[QStringLiteral("inicio")] = autotestSnapshot();
            m_autotestMemo[QStringLiteral("staves0")] = staves();
            call(QStringLiteral("voiceStatus"), QStringLiteral("GET"), QStringLiteral("/v1/voice/status"), noBody, {});
            break;
        case 1:
            if (waitTool(QStringLiteral("voiceStatus"))) {
                return;
            }
            check(QStringLiteral("o ditado aparece desligado, com a explicacao"), isOk(QStringLiteral("voiceStatus")) && !data(QStringLiteral("voiceStatus")).value("ditado").toMap().value("disponivel").toBool()
                  && !data(QStringLiteral("voiceStatus")).value("ditado").toMap().value("mensagem").toString().isEmpty(), message(QStringLiteral("voiceStatus")));
            log(QStringLiteral("  ffmpeg=") + yesNo(data(QStringLiteral("voiceStatus")).value("ffmpeg").toBool()));
            notation->interaction()->clearSelection();
            call(QStringLiteral("chords"), QStringLiteral("POST"), QStringLiteral("/v1/voice/harmony/text"), chordsBody({ { "instrument", "piano" }, { "start_measure", 1 } }), applyOpts);
            break;
        case 2: {
            if (waitTool(QStringLiteral("chords"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("chords"));
            check(QStringLiteral("acordes do texto: piano NOVO com duas pautas (add_part + troca com 2 <part>)"),
                  isOk(QStringLiteral("chords")) && opKinds(r) == QLatin1String("add_part,replace_region") && partsInOp(r) == 2, opKinds(r) + QStringLiteral(" partes=") + QString::number(partsInOp(r)) + QStringLiteral(" ") + message(QStringLiteral("chords")).left(160));
            check(QStringLiteral("o piano novo entrou com 2 pautas e notas vermelhas"), m_hasProposal && staves() == m_autotestMemo.value("staves0").toInt() + 2 && !autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")),
                  snapshot() + QStringLiteral(" pautasDoMuseScore=") + QString::number(staves()));
            rejectProposal();
            check(QStringLiteral("Rejeitar tira o piano novo"), autotestSnapshot() == m_autotestMemo.value("inicio").toString() && staves() == m_autotestMemo.value("staves0").toInt(), snapshot());
            selectPart(0, 0, 3);   // o piano que já existe (duas pautas)
            const QVariantMap t = targetPart();
            check(QStringLiteral("o destino da pauta selecionada diz que o piano tem 2 pautas"), t.value("token").toString() == QLatin1String("p0") && t.value("staves").toInt() == 2,
                  t.value("token").toString() + QStringLiteral(" pautas=") + t.value("staves").toString() + QStringLiteral(" instrumento=") + t.value("instrument").toString());
            m_autotestMemo[QStringLiteral("alvoPiano")] = t;
            call(QStringLiteral("chords"), QStringLiteral("POST"), QStringLiteral("/v1/voice/harmony/text"),
                 chordsBody({ { "part", t.value("token").toString() }, { "instrument", t.value("instrument").toString() }, { "part_staves", t.value("staves").toInt() },
                              { "start_measure", t.value("startMeasure").toInt() }, { "start_index", t.value("startIndex").toInt() } }), applyOpts);
        } break;
        case 3: {
            if (waitTool(QStringLiteral("chords"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("chords"));
            check(QStringLiteral("acordes no piano que existe: so troca os compassos, com 2 <part>"), isOk(QStringLiteral("chords")) && opKinds(r) == QLatin1String("replace_region") && partsInOp(r) == 2,
                  opKinds(r) + QStringLiteral(" partes=") + QString::number(partsInOp(r)) + QStringLiteral(" ") + message(QStringLiteral("chords")).left(160));
            check(QStringLiteral("o piano continua com 2 pautas e ganhou notas vermelhas"), m_hasProposal && staves() == m_autotestMemo.value("staves0").toInt() && !autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")), snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar volta ao que era"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
            selectPart(1, 0, 3);   // o violino (uma pauta)
            const QVariantMap t = targetPart();
            check(QStringLiteral("o destino do violino diz 1 pauta"), t.value("token").toString() == QLatin1String("p1") && t.value("staves").toInt() == 1, t.value("token").toString() + QStringLiteral(" ") + t.value("staves").toString());
            call(QStringLiteral("chords"), QStringLiteral("POST"), QStringLiteral("/v1/voice/harmony/text"),
                 chordsBody({ { "part", t.value("token").toString() }, { "instrument", t.value("instrument").toString() }, { "part_staves", t.value("staves").toInt() },
                              { "start_measure", t.value("startMeasure").toInt() }, { "start_index", t.value("startIndex").toInt() } }), applyOpts);
        } break;
        case 4: {
            if (waitTool(QStringLiteral("chords"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("chords"));
            check(QStringLiteral("acordes numa pauta de uma so: uma troca com 1 <part>"), isOk(QStringLiteral("chords")) && opKinds(r) == QLatin1String("replace_region") && partsInOp(r) == 1,
                  opKinds(r) + QStringLiteral(" partes=") + QString::number(partsInOp(r)) + QStringLiteral(" ") + message(QStringLiteral("chords")).left(160));
            check(QStringLiteral("o violino ganhou notas vermelhas sem invadir o piano"), m_hasProposal && staves() == m_autotestMemo.value("staves0").toInt(), snapshot());
            rejectProposal();
            check(QStringLiteral("Rejeitar volta ao que era"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
            notation->interaction()->clearSelection();
            call(QStringLiteral("melody"), QStringLiteral("POST"), QStringLiteral("/v1/voice/melody"),
                 { { "audio", QJsonObject { { "path", file(QStringLiteral("melodia.wav")) } } }, { "time_signature", "4/4" }, { "octave_shift", 0 },
                   { "target", QJsonObject { { "instrument", "violin" }, { "start_measure", 1 } } }, { "work_id", m_workId }, { "save_idea", false } }, applyOpts);
        } break;
        case 5: {
            if (waitTool(QStringLiteral("melody"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("melody"));
            check(QStringLiteral("melodia do audio: notas escritas numa pauta nova de violino"), isOk(QStringLiteral("melody")) && opKinds(r) == QLatin1String("add_part,replace_region") && m_hasProposal
                  && r.value("melody").toMap().value("notes").toInt() >= 6, opKinds(r) + QStringLiteral(" notas=") + r.value("melody").toMap().value("notes").toString() + QStringLiteral(" ") + message(QStringLiteral("melody")).left(160));
            log(QStringLiteral("  resumo: ") + r.value("melody").toMap().value("summary").toString());
            rejectProposal();
            call(QStringLiteral("command"), QStringLiteral("POST"), QStringLiteral("/v1/voice/command"),
                 { { "audio", QJsonObject { { "path", file(QStringLiteral("melodia.wav")) } } }, { "command", "violinos tocam isto" }, { "start_measure", 1 } },
                 { { "busy", true }, { "label", "Entendendo o pedido" }, { "context", true }, { "formation", true }, { "apply", "proposal" } });
        } break;
        case 6: {
            if (waitTool(QStringLiteral("command"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("command"));
            check(QStringLiteral("audio com pedido: a IA entendeu 'inserir' e a melodia entrou"), isOk(QStringLiteral("command")) && r.value("action").toString() == QLatin1String("inserir") && m_hasProposal,
                  r.value("action").toString() + QStringLiteral(" ") + message(QStringLiteral("command")).left(160));
            rejectProposal();
            call(QStringLiteral("chords"), QStringLiteral("POST"), QStringLiteral("/v1/voice/harmony/photo"),
                 { { "photo", QJsonObject { { "path", file(QStringLiteral("cifra.png")) } } }, { "time_signature", "4/4" }, { "key_fifths", 0 }, { "hint", "" },
                   { "target", QJsonObject { { "instrument", "piano" }, { "start_measure", 1 } } }, { "work_id", m_workId }, { "save_idea", false }, { "with_symbols", true } }, applyOpts);
        } break;
        case 7: {
            if (waitTool(QStringLiteral("chords"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("chords"));
            check(QStringLiteral("acordes da foto: 4 acordes num piano novo"), isOk(QStringLiteral("chords")) && r.value("chords").toList().size() == 4 && m_hasProposal && staves() == m_autotestMemo.value("staves0").toInt() + 2,
                  QString::number(r.value("chords").toList().size()) + QStringLiteral(" ") + message(QStringLiteral("chords")).left(160));
            rejectProposal();
            call(QStringLiteral("chords"), QStringLiteral("POST"), QStringLiteral("/v1/voice/harmony/audio"),
                 { { "audio", QJsonObject { { "path", file(QStringLiteral("acordes.wav")) } } }, { "time_signature", "4/4" }, { "resolution", "auto" }, { "bpm", 120 },
                   { "target", QJsonObject { { "instrument", "piano" }, { "start_measure", 1 } } }, { "work_id", m_workId }, { "save_idea", false }, { "with_symbols", true } }, applyOpts);
        } break;
        case 8: {
            if (waitTool(QStringLiteral("chords"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("chords"));
            check(QStringLiteral("acordes do audio: acha acordes e escreve no piano"), isOk(QStringLiteral("chords")) && r.value("chords").toList().size() >= 3 && m_hasProposal,
                  QString::number(r.value("chords").toList().size()) + QStringLiteral(" ") + message(QStringLiteral("chords")).left(160));
            rejectProposal();
            check(QStringLiteral("tudo voltou ao que era"), autotestSnapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
            call(QStringLiteral("map"), QStringLiteral("POST"), QStringLiteral("/v1/map"), { { "work_id", m_workId }, { "profile", "" }, { "explain", true } },
                 { { "busy", true }, { "label", "Montando o mapa" }, { "musicxml", true } });
        } break;
        case 9: {
            if (waitTool(QStringLiteral("map"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("map"));
            check(QStringLiteral("mapa da peca: secoes, curva de intensidade e resumo"), isOk(QStringLiteral("map")) && !r.value("sections").toList().isEmpty() && !r.value("curve").toList().isEmpty() && !r.value("summary").toString().isEmpty(),
                  message(QStringLiteral("map")));
            log(QStringLiteral("  ") + r.value("summary").toString().left(200).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            QJsonArray sections;
            for (const QVariant& s : r.value("sections").toList()) {
                const QVariantMap m = s.toMap();
                sections.append(QJsonObject { { "name", "Tema (meu nome)" }, { "start_measure", m.value("start_measure").toInt() }, { "end_measure", m.value("end_measure").toInt() } });
                break;
            }
            m_autotestMemo[QStringLiteral("lastMeasure")] = r.value("measures");
            call(QStringLiteral("mapSave"), QStringLiteral("PUT"), QStringLiteral("/v1/map"), { { "work_id", m_workId }, { "sections", sections } }, {});
        } break;
        case 10:
            if (waitTool(QStringLiteral("mapSave"))) {
                return;
            }
            check(QStringLiteral("guardar o nome de uma secao"), isOk(QStringLiteral("mapSave")), message(QStringLiteral("mapSave")));
            call(QStringLiteral("mapGet"), QStringLiteral("GET"), QStringLiteral("/v1/map?work=") + encoded(m_workId), noBody, {});
            break;
        case 11:
            if (waitTool(QStringLiteral("mapGet"))) {
                return;
            }
            check(QStringLiteral("o nome guardado volta na proxima vez"), isOk(QStringLiteral("mapGet")) && data(QStringLiteral("mapGet")).value("sections").toList().size() == 1
                  && data(QStringLiteral("mapGet")).value("sections").toList().first().toMap().value("name").toString() == QLatin1String("Tema (meu nome)"), message(QStringLiteral("mapGet")));
            call(QStringLiteral("dictation"), QStringLiteral("POST"), QStringLiteral("/v1/voice/dictation"), { { "audio", QJsonObject { { "path", file(QStringLiteral("melodia.wav")) } } } }, {});
            break;
        case 12:
            if (waitTool(QStringLiteral("dictation"))) {
                return;
            }
            check(QStringLiteral("ditar ainda nao existe: mensagem clara em portugues"), !isOk(QStringLiteral("dictation")) && !message(QStringLiteral("dictation")).isEmpty(), message(QStringLiteral("dictation")).left(200));
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- reaper
    // O que o compositor faz na aba Reaper: o tipo da obra (orquestra ou big band, no caderno), exportar o projeto, a cena de
    // cinema (pontos, andamento, exportar com marcadores e vídeo) e o swing e o mapa da bateria da big band.
    // Use com o cérebro de teste e ATELIER_AUTOTEST_REAPER (pasta de saída, com um video.mp4 e um mapa.json).
    if (mode == QLatin1String("reaper")) {
        const auto data = [&result](const QString& key) { return result(key).value("data").toMap(); };
        const auto isOk = [&result](const QString& key) { return result(key).value("ok").toBool(); };
        const auto message = [&result](const QString& key) { return result(key).value("message").toString(); };
        const QString folder = qEnvironmentVariable("ATELIER_AUTOTEST_REAPER");
        const auto readFile = [](const QString& path) {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        const QJsonObject noBody;
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("R0 inicio: perfil=[") + m_profile + QStringLiteral("] obra=") + m_workId);
            setProfile(QStringLiteral("bigband"));
            break;
        case 1:
            if (waitTool(QStringLiteral("perfil"))) {
                return;
            }
            check(QStringLiteral("o tipo da obra vira Big band (guardado no caderno)"), isOk(QStringLiteral("perfil")) && m_profile == QLatin1String("bigband"), message(QStringLiteral("perfil")) + m_profile);
            m_autotestMemo.remove(QStringLiteral("res:perfil"));
            setProfile(QStringLiteral("orquestra"));
            break;
        case 2:
            if (waitTool(QStringLiteral("perfil"))) {
                return;
            }
            check(QStringLiteral("e volta para Orquestra"), isOk(QStringLiteral("perfil")) && m_profile == QLatin1String("orquestra"), m_profile);
            call(QStringLiteral("reaperExport"), QStringLiteral("POST"), QStringLiteral("/v1/reaper"), { { "destino", folder + QStringLiteral("/orquestra") }, { "nome", "Teste orquestra" } },
                 { { "busy", true }, { "label", "Montando o projeto" }, { "musicxml", true } });
            break;
        case 3: {
            if (waitTool(QStringLiteral("reaperExport"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("reaperExport"));
            check(QStringLiteral("exportar para o Reaper: projeto gravado com 2 faixas"), isOk(QStringLiteral("reaperExport")) && QFileInfo::exists(r.value("caminho").toString()) && r.value("faixas").toInt() >= 2,
                  message(QStringLiteral("reaperExport")) + r.value("caminho").toString());
            log(QStringLiteral("  projeto: ") + r.value("caminho").toString());
            openFolder(r.value("caminho").toString());
            call(QStringLiteral("reaperExport"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/reaper"),
                 { { "destino", folder + QStringLiteral("/bigband") }, { "nome", "Teste big band" }, { "swing", 2 }, { "mapa_bateria", folder + QStringLiteral("/mapa.json") } },
                 { { "busy", true }, { "label", "Montando o projeto de big band" }, { "musicxml", true } });
        } break;
        case 4: {
            if (waitTool(QStringLiteral("reaperExport"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("reaperExport"));
            check(QStringLiteral("exportar como big band, com swing e mapa da bateria"), isOk(QStringLiteral("reaperExport")) && QFileInfo::exists(r.value("caminho").toString()), message(QStringLiteral("reaperExport")));
            call(QStringLiteral("reaperExport"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/reaper"),
                 { { "destino", folder + QStringLiteral("/bigband2") }, { "mapa_bateria", folder + QStringLiteral("/nao-existe.json") } },
                 { { "busy", true }, { "musicxml", true } });
        } break;
        case 5:
            if (waitTool(QStringLiteral("reaperExport"))) {
                return;
            }
            // A obra de teste não tem bateria: o mapa só é lido quando há bateria (o erro de mapa que não existe é coberto nos testes do cérebro).
            check(QStringLiteral("mapa de bateria numa obra sem bateria nao atrapalha"), isOk(QStringLiteral("reaperExport")), message(QStringLiteral("reaperExport")).left(160));
            call(QStringLiteral("sceneSave"), QStringLiteral("PUT"), QStringLiteral("/v1/cinema/pontos"),
                 { { "work", m_workId }, { "fps", 24 }, { "drop_frame", false }, { "inicio", "00:00:02:00" }, { "video", folder + QStringLiteral("/video.mp4") },
                   { "pontos", QJsonArray { QJsonObject { { "tempo", "00:00:05:00" }, { "rotulo", "Corte para a rua" }, { "prioridade", "alta" } },
                                            QJsonObject { { "tempo", "00:00:12:00" }, { "rotulo", "Ela chora" }, { "prioridade", "media" } },
                                            QJsonObject { { "tempo", "00:00:20:00" }, { "rotulo", "Entra a luz" }, { "prioridade", "baixa" }, { "fim", "00:00:24:00" } } } } }, {});
            break;
        case 6:
            if (waitTool(QStringLiteral("sceneSave"))) {
                return;
            }
            check(QStringLiteral("guardar a cena com 3 pontos"), isOk(QStringLiteral("sceneSave")) && data(QStringLiteral("sceneSave")).value("pontos").toList().size() == 3, message(QStringLiteral("sceneSave")));
            m_autotestMemo[QStringLiteral("pontos")] = data(QStringLiteral("sceneSave")).value("pontos");
            call(QStringLiteral("scene"), QStringLiteral("GET"), QStringLiteral("/v1/cinema/pontos?work=") + encoded(m_workId), noBody, {});
            break;
        case 7:
            if (waitTool(QStringLiteral("scene"))) {
                return;
            }
            check(QStringLiteral("a cena volta do cerebro com o video e o inicio"), isOk(QStringLiteral("scene")) && data(QStringLiteral("scene")).value("pontos").toList().size() == 3
                  && data(QStringLiteral("scene")).value("video").toString().endsWith(QStringLiteral("video.mp4")) && data(QStringLiteral("scene")).value("inicio").toString() == QLatin1String("00:00:02:00"),
                  message(QStringLiteral("scene")));
            call(QStringLiteral("tempoMap"), QStringLiteral("POST"), QStringLiteral("/v1/cinema/andamento"),
                 { { "work", m_workId }, { "limites", QJsonObject { { "bpm_min", 60 }, { "bpm_max", 180 }, { "compasso", "4/4" } } } }, { { "busy", true }, { "label", "Procurando o andamento" } });
            break;
        case 8: {
            if (waitTool(QStringLiteral("tempoMap"))) {
                return;
            }
            const QVariantList suggestions = data(QStringLiteral("tempoMap")).value("sugestoes").toList();
            check(QStringLiteral("sugerir o andamento: opcoes com explicacao"), isOk(QStringLiteral("tempoMap")) && !suggestions.isEmpty() && !suggestions.first().toMap().value("acertos").toList().isEmpty(), message(QStringLiteral("tempoMap")));
            if (suggestions.isEmpty()) {
                finish();
                return;
            }
            log(QStringLiteral("  ") + suggestions.first().toMap().value("titulo").toString() + QStringLiteral(": ") + suggestions.first().toMap().value("resumo").toString().left(140));
            // "Usar esta sugestão": os pontos ganham o compasso e o tempo em que caem
            QJsonArray points;
            const QVariantList hits = suggestions.first().toMap().value("acertos").toList();
            for (const QVariant& pv : m_autotestMemo.value("pontos").toList()) {
                QVariantMap p = pv.toMap();
                for (const QVariant& hv : hits) {
                    if (hv.toMap().value("id") == p.value("id")) {
                        p["compasso"] = hv.toMap().value("compasso");
                        p["tempo_no_compasso"] = hv.toMap().value("tempo");
                    }
                }
                points.append(QJsonObject { { "id", p.value("id").toString() }, { "tempo", p.value("tempo").toString() }, { "rotulo", p.value("rotulo").toString() },
                                            { "prioridade", p.value("prioridade").toString() }, { "compasso", QJsonValue::fromVariant(p.value("compasso")) },
                                            { "tempo_no_compasso", QJsonValue::fromVariant(p.value("tempo_no_compasso")) } });
            }
            call(QStringLiteral("sceneSave"), QStringLiteral("PUT"), QStringLiteral("/v1/cinema/pontos"), { { "work", m_workId }, { "pontos", points } }, {});
        } break;
        case 9:
            if (waitTool(QStringLiteral("sceneSave"))) {
                return;
            }
            check(QStringLiteral("os pontos guardaram o compasso onde caem"), isOk(QStringLiteral("sceneSave")) && data(QStringLiteral("sceneSave")).value("pontos").toList().first().toMap().value("compasso").toInt() > 0, message(QStringLiteral("sceneSave")));
            call(QStringLiteral("reaperExport"), QStringLiteral("POST"), QStringLiteral("/v1/cinema/reaper"),
                 { { "work", m_workId }, { "ancorar", true }, { "destino", folder + QStringLiteral("/cinema") }, { "nome", "Teste cinema" } },
                 { { "busy", true }, { "label", "Montando o projeto com os marcadores" }, { "musicxml", true } });
            break;
        case 10: {
            if (waitTool(QStringLiteral("reaperExport"))) {
                return;
            }
            const QVariantMap r = data(QStringLiteral("reaperExport"));
            const QString rpp = readFile(r.value("caminho").toString());
            check(QStringLiteral("exportar com marcadores e video"), isOk(QStringLiteral("reaperExport")) && rpp.contains(QStringLiteral("MARKER")) && rpp.contains(QStringLiteral("video.mp4")) && rpp.contains(QStringLiteral("Corte para a rua")),
                  message(QStringLiteral("reaperExport")) + QStringLiteral(" marcador=") + yesNo(rpp.contains(QStringLiteral("MARKER"))) + QStringLiteral(" video=") + yesNo(rpp.contains(QStringLiteral("video.mp4"))));
            // apagar um ponto
            QJsonArray rest;
            const QVariantList all = data(QStringLiteral("sceneSave")).value("pontos").toList();
            (void)all;
            call(QStringLiteral("scene"), QStringLiteral("GET"), QStringLiteral("/v1/cinema/pontos?work=") + encoded(m_workId), noBody, {});
        } break;
        case 11: {
            if (waitTool(QStringLiteral("scene"))) {
                return;
            }
            QJsonArray rest;
            const QVariantList points = data(QStringLiteral("scene")).value("pontos").toList();
            for (int i = 1; i < points.size(); ++i) {   // tira o primeiro
                const QVariantMap p = points.at(i).toMap();
                rest.append(QJsonObject { { "id", p.value("id").toString() }, { "tempo", p.value("tempo").toString() }, { "rotulo", p.value("rotulo").toString() }, { "prioridade", p.value("prioridade").toString() } });
            }
            call(QStringLiteral("sceneSave"), QStringLiteral("PUT"), QStringLiteral("/v1/cinema/pontos"), { { "work", m_workId }, { "pontos", rest } }, {});
        } break;
        case 12:
            if (waitTool(QStringLiteral("sceneSave"))) {
                return;
            }
            check(QStringLiteral("apagar um ponto da cena"), isOk(QStringLiteral("sceneSave")) && data(QStringLiteral("sceneSave")).value("pontos").toList().size() == 2, message(QStringLiteral("sceneSave")));
            call(QStringLiteral("sceneSave"), QStringLiteral("PUT"), QStringLiteral("/v1/cinema/pontos"), { { "work", m_workId }, { "pontos", QJsonArray { QJsonObject { { "tempo", "99:99:99:99" }, { "rotulo", "x" } } } } }, {});
            break;
        case 13:
            if (waitTool(QStringLiteral("sceneSave"))) {
                return;
            }
            check(QStringLiteral("tempo invalido: mensagem em portugues"), !isOk(QStringLiteral("sceneSave")) && !message(QStringLiteral("sceneSave")).isEmpty(), message(QStringLiteral("sceneSave")).left(160));
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // Outros modos ainda não existem nesta versão.
    autotestLog(QStringLiteral("FALHOU: modo desconhecido ") + mode);
    m_autotestTimer.stop();
}
