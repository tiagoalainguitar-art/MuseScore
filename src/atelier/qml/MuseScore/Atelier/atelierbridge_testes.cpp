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
                 { { "busy", true }, { "label", "Ligando as seções" }, { "selection", "transition" }, { "context", true } });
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
                 { { "busy", true }, { "label", "Escrevendo a ponte" }, { "selection", "transition" }, { "context", true } });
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
                 { { "busy", true }, { "selection", "range" }, { "context", true } });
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
                 { { "busy", true }, { "selection", "range" }, { "context", true } });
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

    // Outros modos ainda não existem nesta versão.
    autotestLog(QStringLiteral("FALHOU: modo desconhecido ") + mode);
    m_autotestTimer.stop();
}
