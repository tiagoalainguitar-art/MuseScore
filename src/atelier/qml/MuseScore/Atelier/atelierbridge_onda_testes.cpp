/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Teste automático do ditado e da big band (modos ditado, bigband e bigbandverify). Só roda com ATELIER_AUTOTEST=1 e um
 * cérebro de teste em ATELIER_BRAIN_URL (ver fork/LEIA-ME.md). Cada passo escreve "[ok]" ou "[FALHOU]" no log.
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <map>
#include <set>

#include <QDir>
#include <QFile>
#include <QJsonDocument>

#include "engraving/dom/drumset.h"
#include "engraving/dom/engravingitem.h"

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::engraving;
using namespace mu::notation;

namespace {
//! As notas de uma pauta (todas as vozes), só para o teste automático.
std::vector<Note*> partNotes(Score* score, const Part* part)
{
    std::vector<Note*> notes;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (Note* n : notesOf(s, staff2track(part->staves().front()->idx()), staff2track(part->staves().back()->idx() + 1))) {
            notes.push_back(n);
        }
    }
    return notes;
}

int harmonyCount(Score* score)
{
    int count = 0;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (const EngravingItem* a : s->annotations()) {
            count += a->isHarmony() ? 1 : 0;
        }
    }
    return count;
}

QString instrumentIds(Score* score)
{
    QStringList ids;
    for (const Part* part : score->parts()) {
        ids.append(part->instrument()->id().toQString());
    }
    return ids.join(QLatin1Char(','));
}

QString readLog()
{
    QFile file(qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Atelier/logs/autotest.log"));
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}
}

void AtelierBridge::autotestOndaStep(const INotationPtr& notation)
{
    const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    Score* score = notation->elements()->msScore();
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
    };
    const auto call = [this](const QString& key, const QString& verb, const QString& path, const QJsonObject& body, const QVariantMap& options) {
        m_autotestMemo.remove(QStringLiteral("res:") + key);
        callTool(key, verb, path, body.toVariantMap(), options);
    };
    const auto forget = [this](const QString& key) { m_autotestMemo.remove(QStringLiteral("res:") + key); };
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
    const auto isOk = [&result](const QString& key) { return result(key).value("ok").toBool(); };
    const auto data = [&result](const QString& key) { return result(key).value("data").toMap(); };
    const auto message = [&result](const QString& key) { return result(key).value("message").toString(); };

    if (m_autotestStep == 0 && !m_autotestMemo.contains(QStringLiteral("ligado"))) {
        m_autotestMemo[QStringLiteral("ligado")] = true;
        connect(this, &AtelierBridge::toolFinished, this, [this](const QString& key, bool ok, const QVariant& value, const QString& text) {
            m_autotestMemo[QStringLiteral("res:") + key] = QVariantMap { { "ok", ok }, { "data", value }, { "message", text } };
        });
    }

    // ---------------------------------------------------------------------------------------- ditado
    // O ditado com o Whisper de mentira do cérebro de teste (ou o de verdade, com o modelo já copiado para ATELIER_DADOS):
    // estado, idioma, baixar com andamento, Cancelar, baixar de novo, transcrever uma gravação e uma gravação sem fala.
    // ATELIER_AUTOTEST_DITADO: a pasta com fala.wav e silencio.wav.
    if (mode == QLatin1String("ditado")) {
        const QString folder = qEnvironmentVariable("ATELIER_AUTOTEST_DITADO");
        const auto transcribe = [&call, &folder](const QString& file) {
            call(QStringLiteral("dictation"), QStringLiteral("POST"), QStringLiteral("/v1/dictation/transcribe"),
                 { { "audio", QJsonObject { { "path", folder + QLatin1Char('/') + file } } }, { "vocabulario", "Sinfonia de teste" } },
                 { { "busy", true }, { "label", "Ouvindo a gravação" } });
        };
        switch (m_autotestStep++) {
        case 0:
            log(QStringLiteral("D0 inicio: ditado=") + QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(m_dictation)).toJson(QJsonDocument::Compact)));
            m_dictation.clear();
            refreshDictation();
            break;
        case 1:
            if (m_dictation.isEmpty() && ++m_autotestWaitTicks < 30) {
                --m_autotestStep;
                return;
            }
            m_autotestWaitTicks = 0;
            if (m_dictation.value("instalado").toBool()) {
                // Verificação com o modelo de verdade: pula o download.
                check(QStringLiteral("o modelo de verdade ja esta instalado (verificacao real)"), true, m_dictation.value("mensagem").toString());
                m_autotestMemo[QStringLiteral("real")] = true;
                m_autotestStep = 9;
                transcribe(QStringLiteral("fala.wav"));
                return;
            }
            check(QStringLiteral("estado: nao instalado, com o tamanho"), !m_dictation.value("instalado").toBool() && m_dictation.value("tamanho_mb").toInt() > 100
                  && m_dictation.value("idioma").toString() == QLatin1String("pt"), m_dictation.value("mensagem").toString());
            transcribe(QStringLiteral("fala.wav"));
            break;
        case 2:
            if (waitTool(QStringLiteral("dictation"))) {
                return;
            }
            check(QStringLiteral("ditar sem o modelo: pede para baixar"), !isOk(QStringLiteral("dictation")) && message(QStringLiteral("dictation")).contains(QStringLiteral("Baixar o ditado")),
                  message(QStringLiteral("dictation")));
            forget(QStringLiteral("dictationLanguage"));
            setDictationLanguage(QStringLiteral("en"));
            break;
        case 3:
            if (waitTool(QStringLiteral("dictationLanguage"))) {
                return;
            }
            check(QStringLiteral("idioma: ingles guardado no cerebro"), isOk(QStringLiteral("dictationLanguage")) && m_dictation.value("idioma").toString() == QLatin1String("en"),
                  m_dictation.value("idioma").toString());
            forget(QStringLiteral("dictationLanguage"));
            setDictationLanguage(QStringLiteral("xx"));
            break;
        case 4:
            if (waitTool(QStringLiteral("dictationLanguage"))) {
                return;
            }
            check(QStringLiteral("idioma invalido: mensagem em portugues e o ajuste fica"), !isOk(QStringLiteral("dictationLanguage")) && message(QStringLiteral("dictationLanguage")).contains(QStringLiteral("idioma"))
                  && m_dictation.value("idioma").toString() == QLatin1String("en"), message(QStringLiteral("dictationLanguage")));
            forget(QStringLiteral("dictationLanguage"));
            setDictationLanguage(QStringLiteral("pt"));
            break;
        case 5:
            if (waitTool(QStringLiteral("dictationLanguage"))) {
                return;
            }
            check(QStringLiteral("idioma: volta a portugues"), m_dictation.value("idioma").toString() == QLatin1String("pt"));
            forget(QStringLiteral("dictationDownload"));
            m_autotestMemo[QStringLiteral("maior")] = 0;
            downloadDictation();
            break;
        case 6: {
            // O andamento aparece (o relógio consulta o cérebro a cada segundo); depois de passar de 0, Cancelar.
            const int pct = m_dictation.value("porcentagem").toInt();
            if ((!m_dictation.value("baixando").toBool() || pct <= 0) && ++m_autotestWaitTicks < 60) {
                --m_autotestStep;
                return;
            }
            m_autotestWaitTicks = 0;
            check(QStringLiteral("baixando: o andamento aparece"), m_dictation.value("baixando").toBool() && pct > 0 && pct < 100 && m_dictationTimer.isActive(),
                  m_dictation.value("mensagem").toString());
            cancelDictationDownload();
        } break;
        case 7:
            if (waitTool(QStringLiteral("dictationDownload"))) {
                return;
            }
            check(QStringLiteral("Cancelar para o download (e diz que o baixado fica guardado)"), !isOk(QStringLiteral("dictationDownload")) && !m_dictation.value("baixando").toBool()
                  && !m_dictation.value("instalado").toBool() && message(QStringLiteral("dictationDownload")).contains(QStringLiteral("cancelado")) && !m_dictationTimer.isActive(),
                  message(QStringLiteral("dictationDownload")));
            forget(QStringLiteral("dictationDownload"));
            downloadDictation();
            break;
        case 8:
            if (m_dictation.value("baixando").toBool()) {
                m_autotestMemo[QStringLiteral("maior")] = std::max(m_autotestMemo.value("maior").toInt(), m_dictation.value("porcentagem").toInt());
            }
            if (waitTool(QStringLiteral("dictationDownload"))) {
                return;
            }
            check(QStringLiteral("baixar de novo: termina instalado"), isOk(QStringLiteral("dictationDownload")) && m_dictation.value("instalado").toBool() && !m_dictationTimer.isActive(),
                  message(QStringLiteral("dictationDownload")) + QStringLiteral(" (maior andamento visto: ") + m_autotestMemo.value("maior").toString() + QStringLiteral("%)"));
            transcribe(QStringLiteral("fala.wav"));
            check(QStringLiteral("transcrevendo: a faixa Processando/Cancelar liga"), workBusy() && m_toolLabel == QStringLiteral("Ouvindo a gravação"), m_toolLabel);
            break;
        case 9: {
            if (waitTool(QStringLiteral("dictation"))) {
                return;
            }
            const QString text = data(QStringLiteral("dictation")).value("text").toString();
            check(QStringLiteral("transcrever a gravacao: o texto volta"), isOk(QStringLiteral("dictation")) && !text.trimmed().isEmpty() && !workBusy(),
                  QStringLiteral("[") + text + QStringLiteral("] idioma=") + data(QStringLiteral("dictation")).value("idioma").toString()
                  + QStringLiteral(" tempo=") + data(QStringLiteral("dictation")).value("tempo_s").toString() + QStringLiteral(" s ") + message(QStringLiteral("dictation")));
            transcribe(QStringLiteral("silencio.wav"));
        } break;
        case 10:
            if (waitTool(QStringLiteral("dictation"))) {
                return;
            }
            // Silêncio puro: o leitor de áudio recusa (erro em português); só ruído/tom: texto vazio com aviso. Os dois servem.
            check(QStringLiteral("gravacao sem fala: aviso em portugues, nada inventado"),
                  (!isOk(QStringLiteral("dictation")) && !message(QStringLiteral("dictation")).isEmpty())
                  || (isOk(QStringLiteral("dictation")) && data(QStringLiteral("dictation")).value("text").toString().isEmpty() && !data(QStringLiteral("dictation")).value("aviso").toString().isEmpty()),
                  isOk(QStringLiteral("dictation")) ? data(QStringLiteral("dictation")).value("aviso").toString() : message(QStringLiteral("dictation")));
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- bigbandverify
    // A janela nova aberta por "Nova partitura de big band": confere os instrumentos que o MuseScore escolheu e o tipo da obra.
    if (mode == QLatin1String("bigbandverify")) {
        switch (m_autotestStep++) {
        case 0:
            // O caderno chega, e o tipo da obra é gravado logo depois de abrir: espera até ~30 s.
            if (m_profile != QLatin1String("bigband") && ++m_autotestWaitTicks < 45) {
                --m_autotestStep;
                return;
            }
            m_autotestWaitTicks = 0;
            log(QStringLiteral("BV1 partitura nova aberta: ") + globalContext()->currentProject()->path().toQString());
            log(QStringLiteral("  instrumentos: ") + instrumentIds(score));
            check(QStringLiteral("BV a partitura nova abre com os 17 instrumentos certos"),
                  instrumentIds(score) == qEnvironmentVariable("ATELIER_AUTOTEST_BB_ESPERADO"), qEnvironmentVariable("ATELIER_AUTOTEST_BB_ESPERADO"));
            check(QStringLiteral("BV o tipo da obra virou Big band sozinho"), m_profile == QLatin1String("bigband"), m_profile);
            log(QStringLiteral("BV fim"));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    // ---------------------------------------------------------------------------------------- bigband
    // Use com obras/bigband_teste.musicxml (o modelo de partitura do cérebro com uma melodia no Trompete 1 e cifras na guitarra).
    // Confere: os instrumentos que o MuseScore escolheu, as cifras lidas da partitura, o arranjador, o baixo e a bateria
    // (colada na pauta de bateria: notas, cabeças, vozes; Rejeitar e Ctrl+Z), e a partitura nova aberta em outra janela.
    if (mode != QLatin1String("bigband")) {
        return;
    }
    const auto partIndex = [score](const QString& instrumentId) {
        for (size_t i = 0; i < score->parts().size(); ++i) {
            if (score->parts()[i]->instrument()->id() == muse::String::fromQString(instrumentId)) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };
    const auto notesIn = [score](int index) { return index >= 0 ? static_cast<int>(partNotes(score, score->parts()[index]).size()) : -1; };
    const auto snapshot = [this, score]() {
        return autotestSnapshot() + QStringLiteral(" compassos=") + QString::number(score->nmeasures());
    };
    const int trumpet1 = partIndex(QStringLiteral("bb-trumpet"));
    const int drums = partIndex(QStringLiteral("drumset"));
    const int bass = partIndex(QStringLiteral("contrabass"));
    const QJsonObject noBody;

    switch (m_autotestStep++) {
    case 0:
        log(QStringLiteral("B0 inicio: ") + snapshot());
        log(QStringLiteral("  instrumentos: ") + instrumentIds(score));
        m_autotestMemo[QStringLiteral("inicio")] = snapshot();
        call(QStringLiteral("bbPadrao"), QStringLiteral("GET"), QStringLiteral("/v1/bigband/formacao_padrao"), noBody, {});
        break;
    case 1: {
        if (waitTool(QStringLiteral("bbPadrao"))) {
            return;
        }
        QStringList expected;
        for (const QVariant& v : data(QStringLiteral("bbPadrao")).value("pautas").toList()) {
            expected.append(v.toMap().value("musescore_instrument").toString());
        }
        qputenv("ATELIER_AUTOTEST_BB_ESPERADO", expected.join(QLatin1Char(',')).toUtf8());   // a janela nova confere o mesmo
        check(QStringLiteral("o MuseScore escolhe o instrumento que o cerebro pediu em cada uma das 17 pautas"), instrumentIds(score) == expected.join(QLatin1Char(',')),
              QStringLiteral("esperado ") + expected.join(QLatin1Char(',')));
        const Part* drumPart = drums >= 0 ? score->parts()[drums] : nullptr;
        const Part* piano = score->parts().size() > 13 ? score->parts()[13] : nullptr;
        check(QStringLiteral("a bateria e uma pauta de percussao do MuseScore (drumset) e o piano tem 2 pautas"),
              drumPart && drumPart->instrument()->useDrumset() && drumPart->instrument()->drumset() && piano && piano->nstaves() == 2,
              QStringLiteral("bateria=") + QString::number(drums) + QStringLiteral(" piano pautas=") + QString::number(piano ? piano->nstaves() : 0));
        check(QStringLiteral("as cifras da guitarra entraram como cifras do MuseScore"), harmonyCount(score) == 12, QString::number(harmonyCount(score)));
        forget(QStringLiteral("perfil"));
        setProfile(QStringLiteral("bigband"));
    } break;
    case 2:
        if (waitTool(QStringLiteral("perfil"))) {
            return;
        }
        check(QStringLiteral("o tipo da obra vira Big band"), m_profile == QLatin1String("bigband"), m_profile);
        call(QStringLiteral("bbChords"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/cifras_da_partitura"), noBody, { { "selection", "all" } });
        break;
    case 3: {
        if (waitTool(QStringLiteral("bbChords"))) {
            return;
        }
        const QString chords = data(QStringLiteral("bbChords")).value("cifras").toString();
        check(QStringLiteral("ler as cifras da partitura (a ponte manda o <harmony> no MusicXML)"), isOk(QStringLiteral("bbChords")) && chords.contains(QStringLiteral("Cm7"))
              && chords.contains(QStringLiteral("F7")) && chords.contains(QStringLiteral("maj7")), chords + message(QStringLiteral("bbChords")));
        call(QStringLiteral("bbUnderstand"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/arranjar/entender"), { { "comando", "drop 2 para saxs e trompetes" } }, {});
    } break;
    case 4:
        if (waitTool(QStringLiteral("bbUnderstand"))) {
            return;
        }
        check(QStringLiteral("o que entendi: sem IA, com o texto"), isOk(QStringLiteral("bbUnderstand")) && !data(QStringLiteral("bbUnderstand")).value("por_ia").toBool()
              && !data(QStringLiteral("bbUnderstand")).value("entendi").toString().isEmpty(), data(QStringLiteral("bbUnderstand")).value("entendi").toString());
        m_autotestMemo[QStringLiteral("inicio")] = snapshot();   // depois de gravar o tipo da obra (que pode marcar a obra como modificada)
        selectStaffMeasures(notation, score->parts()[trumpet1]->staves().front()->idx(), 0, 3);   // a melodia: Trompete 1, compassos 1 a 4
        call(QStringLiteral("bbArrange"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/arranjar"),
             { { "comando", "drop 2 para saxs e trompetes" }, { "cifras", "" }, { "aproximacao", "" }, { "lider", "" } },
             { { "busy", true }, { "label", "Arranjando" }, { "selection", "range" }, { "context", true }, { "apply", "proposal" } });
        break;
    case 5: {
        if (waitTool(QStringLiteral("bbArrange"))) {
            return;
        }
        log(QStringLiteral("  depois de arranjar: ") + snapshot());
        log(QStringLiteral("  notas por pauta: ") + partNoteCountsText(notation));
        log(QStringLiteral("  explicacao: ") + m_explanation.left(600).replace(QLatin1Char('\n'), QLatin1Char(' ')));
        const int alto1 = notesIn(0);
        const int tpt2 = notesIn(trumpet1 + 1);
        check(QStringLiteral("arranjar: a proposta entra em vermelho nos saxes e nos trompetes, com o Entendi"), isOk(QStringLiteral("bbArrange")) && m_hasProposal && alto1 > 0 && tpt2 > 0
              && m_explanation.contains(QStringLiteral("Entendi")), message(QStringLiteral("bbArrange")).left(200));
        check(QStringLiteral("arranjar: nenhuma pauta nova (a obra ja tem as pautas)"), static_cast<int>(score->parts().size()) == 17, QString::number(score->parts().size()));
        rejectProposal();
        check(QStringLiteral("arranjar: Rejeitar volta a obra ao que era"), snapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
        selectStaffMeasures(notation, 0, 0, 7);   // o baixo e a bateria: os compassos, em qualquer pauta (a ponte manda todas)
        call(QStringLiteral("bbBass"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/baixo"),
             { { "cifras", "" }, { "estilo", "walking" }, { "instrumento", "contrabaixo" }, { "seguir_hits", true }, { "semente", 0 } },
             { { "busy", true }, { "label", "Escrevendo o baixo" }, { "selection", "range" }, { "allParts", true }, { "context", true }, { "apply", "proposal" } });
    } break;
    case 6: {
        if (waitTool(QStringLiteral("bbBass"))) {
            return;
        }
        log(QStringLiteral("  depois do baixo: ") + snapshot());
        const int bassNotes = notesIn(bass);
        check(QStringLiteral("baixo: walking nos 8 compassos, na pauta do contrabaixo que ja existe"), isOk(QStringLiteral("bbBass")) && m_hasProposal && bassNotes >= 28
              && static_cast<int>(score->parts().size()) == 17, QString::number(bassNotes) + QStringLiteral(" notas; ") + message(QStringLiteral("bbBass")).left(200));
        rejectProposal();
        check(QStringLiteral("baixo: Rejeitar volta a obra ao que era"), snapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
        selectStaffMeasures(notation, 0, 0, 7);
        call(QStringLiteral("bbDrums"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/bateria"),
             { { "estilo", "swing" }, { "notacao", "groove" }, { "frase", 4 }, { "seguir_hits", true } },
             { { "busy", true }, { "label", "Escrevendo a bateria" }, { "selection", "range" }, { "allParts", true }, { "context", true }, { "apply", "proposal" } });
    } break;
    case 7: {
        if (waitTool(QStringLiteral("bbDrums"))) {
            return;
        }
        log(QStringLiteral("  depois da bateria: ") + snapshot());
        const Part* drumPart = score->parts()[drums];
        const std::vector<Note*> notes = partNotes(score, drumPart);
        std::map<int, int> pitches;
        std::set<int> voices;
        int crosses = 0;
        int invalid = 0;
        for (const Note* n : notes) {
            ++pitches[n->pitch()];
            voices.insert(static_cast<int>(n->voice()));
            crosses += n->headGroup() == NoteHeadGroup::HEAD_CROSS ? 1 : 0;
            invalid += drumPart->instrument()->drumset()->isValid(n->pitch()) ? 0 : 1;
        }
        QStringList histogram;
        for (const auto& [pitch, count] : pitches) {
            histogram.append(QStringLiteral("%1x%2").arg(pitch).arg(count));
        }
        log(QStringLiteral("  bateria: ") + QString::number(notes.size()) + QStringLiteral(" notas; alturas ") + histogram.join(QLatin1Char(' '))
            + QStringLiteral("; vozes ") + QString::number(voices.size()) + QStringLiteral("; cabecas x ") + QString::number(crosses));
        check(QStringLiteral("bateria: colada na pauta de bateria que ja existe (sem pauta nova)"), isOk(QStringLiteral("bbDrums")) && m_hasProposal && notes.size() >= 32
              && static_cast<int>(score->parts().size()) == 17, message(QStringLiteral("bbDrums")).left(200));
        check(QStringLiteral("bateria: cada nota e uma peca do kit do MuseScore (bumbo 36, condução 51, chimbal no pe 44)"), invalid == 0 && pitches.count(36) && pitches.count(51) && pitches.count(44),
              QStringLiteral("fora do kit: ") + QString::number(invalid));
        check(QStringLiteral("bateria: maos e pes em duas vozes, pratos com cabeca x"), voices.size() >= 2 && crosses > 0);
        rejectProposal();
        check(QStringLiteral("bateria: Rejeitar volta a obra ao que era"), snapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
        selectStaffMeasures(notation, 0, 0, 7);
        call(QStringLiteral("bbDrums"), QStringLiteral("POST"), QStringLiteral("/v1/bigband/bateria"),
             { { "estilo", "swing" }, { "notacao", "barras" }, { "frase", 4 }, { "seguir_hits", true } },
             { { "busy", true }, { "label", "Escrevendo a bateria" }, { "selection", "range" }, { "allParts", true }, { "context", true }, { "apply", "proposal" } });
    } break;
    case 8: {
        if (waitTool(QStringLiteral("bbDrums"))) {
            return;
        }
        int slashes = 0;
        for (const Note* n : partNotes(score, score->parts()[drums])) {
            slashes += n->headGroup() == NoteHeadGroup::HEAD_SLASH ? 1 : 0;
        }
        check(QStringLiteral("bateria em barras: a proposta entra na pauta de bateria"), isOk(QStringLiteral("bbDrums")) && m_hasProposal, message(QStringLiteral("bbDrums")).left(120));
        // Limite conhecido: a pauta de bateria do MuseScore decide a cabeça pela peça (a condução é "x"), então as barras chegam
        // como notas da condução com cabeça x; tocam o tempo do mesmo jeito. Só registra (ver o relatório da onda A).
        log(QStringLiteral("  [limite] cabecas de barra (slash) na pauta de bateria: ") + QString::number(slashes));
        acceptProposal();
        check(QStringLiteral("bateria: Aceitar tira o vermelho"), !m_hasProposal && autotestSnapshot().contains(QStringLiteral("notasVermelhas=0")), snapshot());
        notation->interaction()->undo();   // Ctrl+Z
        check(QStringLiteral("bateria: Ctrl+Z desfaz a bateria inteira de uma vez"), snapshot() == m_autotestMemo.value("inicio").toString(), snapshot());
        forget(QStringLiteral("bbNew"));
        newBigbandScore({ { "titulo", "Big band nova do teste" }, { "compassos", 8 }, { "tonalidade", "Eb" }, { "andamento", 160 } });
    } break;
    case 9:
        if (waitTool(QStringLiteral("bbNew"))) {
            return;
        }
        check(QStringLiteral("nova partitura de big band: o cerebro grava e o MuseScore abre (em outra janela)"), isOk(QStringLiteral("bbNew")), message(QStringLiteral("bbNew")));
        m_autotestWaitTicks = 0;
        break;
    case 10:
        // Espera a outra janela conferir a partitura nova (ela escreve "BV fim" no mesmo log).
        if (!readLog().contains(QStringLiteral("BV fim")) && ++m_autotestWaitTicks < 120) {
            --m_autotestStep;
            return;
        }
        check(QStringLiteral("a outra janela conferiu a partitura nova"), readLog().contains(QStringLiteral("BV fim")));
        finish();
        break;
    default: m_autotestTimer.stop(); break;
    }
}
