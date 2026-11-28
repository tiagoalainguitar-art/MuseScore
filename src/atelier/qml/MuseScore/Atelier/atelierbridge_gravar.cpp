/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Gravar e ouvir pelo cérebro (área Gravar e o microfone da Conversa). O MuseScore compilado aqui não tem o Qt Multimedia:
 * quem abre o microfone e a saída de som é o cérebro (sounddevice). A ponte só pede, e acompanha o estado pelo relógio do C++
 * (a regra "nenhum Timer de QML faz trabalho"): a cada 150 ms enquanto grava (o medidor de volume) e a cada 400 ms enquanto
 * toca. Também aqui: o que a partitura diz no ponto de inserção (compasso, andamento e tom), que vai junto de cada pedido.
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <cmath>

#include <QJsonDocument>

#include "engraving/dom/keysig.h"

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::notation;

namespace {
const char* const RECORDER_STATE_PATH = "/v1/voz2/gravacao/estado";
const char* const PLAYER_STATE_PATH = "/v1/voz2/reproducao/estado";
constexpr int RECORDER_POLL_MS = 150;
constexpr int PLAYER_POLL_MS = 400;
}

// ------------------------------------------------------------------ gravar

void AtelierBridge::setRecorder(const QVariantMap& state)
{
    if (state == m_recorder) {
        return;
    }
    m_recorder = state;
    emit recorderChanged();
}

void AtelierBridge::startRecording(const QString& kind, const QVariantMap& body)
{
    const bool dictation = kind == QLatin1String("ditado");
    const QString path = dictation ? QStringLiteral("/v1/dictation/gravar/iniciar") : QStringLiteral("/v1/voz2/gravacao/iniciar");
    QVariantMap request = body;
    const QString owner = request.take(QStringLiteral("owner")).toString();
    if (dictation) {
        m_dictationOwner = owner.isEmpty() ? QStringLiteral("dictationChat") : owner;
    }
    callApi("POST", path, QJsonDocument(QJsonObject::fromVariantMap(request)), [this, kind, owner](int status, const QJsonDocument& json) {
        if (status != 200) {
            if (kind == QLatin1String("ditado")) {
                m_dictationOwner.clear();
            }
            refreshRecorder();
            // "aparelho": o erro é do microfone ou do sistema de áudio (aí vale sugerir "Escolher áudio")
            const QString message = apiError(status, json);
            const bool device = message.contains(QStringLiteral("microfone")) || message.contains(QStringLiteral("sistema de áudio"));
            finishTool(QStringLiteral("recordStart"), false, QVariantMap { { "kind", kind }, { "owner", owner }, { "aparelho", device } }, message);
            return;
        }
        QVariantMap state = json.object().toVariantMap();
        state.remove(QStringLiteral("recuperadas"));
        if (!state.contains(QStringLiteral("finalidade"))) {
            state["finalidade"] = kind;
        }
        setRecorder(state);
        m_recorderFailures = 0;
        m_recorderTimer.start(RECORDER_POLL_MS);
        // As gravações que ficaram pela metade (o cérebro caiu) voltam como tomadas "(recuperada)": a lista se atualiza.
        const QVariantMap result { { "kind", kind }, { "owner", owner },
                                   { "recuperadas", json.object().value(QStringLiteral("recuperadas")).toArray().size() } };
        finishTool(QStringLiteral("recordStart"), true, QVariant(result), QString());
    });
}

void AtelierBridge::pollRecorder()
{
    if (m_recorderPollPending) {   // uma consulta de cada vez
        return;
    }
    m_recorderPollPending = true;
    callApi("GET", QString::fromLatin1(RECORDER_STATE_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_recorderPollPending = false;
        if (status != 200) {
            if (++m_recorderFailures >= MAX_JOB_FAILURES) {   // o cérebro sumiu: para de perguntar e mostra parado
                m_recorderTimer.stop();
                m_recorderFailures = 0;
                setRecorder({ { "estado", "parado" }, { "aviso", tr("O cérebro não responde: a gravação pode ter parado.") } });
            }
            return;
        }
        m_recorderFailures = 0;
        const QVariantMap state = json.object().toVariantMap();
        if (state.value("estado").toString() == QLatin1String("parado")) {
            m_recorderTimer.stop();
            if (!m_dictationStopping) {
                m_dictationOwner.clear();   // nenhum ditado gravando: ninguém espera o texto
            }
        }
        setRecorder(state);
    });
}

void AtelierBridge::checkRecorderOnOpen()
{
    // Uma consulta só, sem aviso se o cérebro ainda não ligou. Um ditado que ficou gravando (o painel foi fechado e aberto
    // de novo) volta à tela com "Parar o ditado"; o texto vai para a Conversa.
    callApi("GET", QString::fromLatin1(RECORDER_STATE_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            return;
        }
        const QVariantMap state = json.object().toVariantMap();
        if (state.value("estado").toString() == QLatin1String("parado")) {
            return;
        }
        if (state.value("finalidade").toString() == QLatin1String("ditado") && m_dictationOwner.isEmpty()) {
            m_dictationOwner = QStringLiteral("dictationChat");
        }
        setRecorder(state);
        m_recorderFailures = 0;
        if (!m_recorderTimer.isActive()) {
            m_recorderTimer.start(RECORDER_POLL_MS);
        }
    });
}

void AtelierBridge::stopDictation()
{
    if (m_dictationStopping) {
        return;
    }
    const QString owner = m_dictationOwner.isEmpty() ? QStringLiteral("dictationChat") : m_dictationOwner;
    // A espera cresce com a fala: o Whisper leva mais ou menos o tempo do áudio, mais o tempo de abrir o modelo.
    const int timeoutMs = 60000 + 4000 * static_cast<int>(m_recorder.value("segundos").toDouble());
    m_dictationStopping = true;
    emit recorderChanged();
    m_recorderTimer.stop();
    callApi("POST", QStringLiteral("/v1/dictation/gravar/parar"), jsonOf({ { "vocabulario", workTitle() } }),
            [this, owner](int status, const QJsonDocument& json) {
        m_dictationStopping = false;
        if (status == 200) {
            m_dictationOwner.clear();   // o campo só deixa de ser o dono quando o texto chegou
        }
        emit recorderChanged();
        refreshRecorder();
        if (status == 0 && json.isNull()) {
            finishTool(owner, false, QVariant(),
                       tr("O ditado demorou demais para escrever (ou o cérebro não respondeu). Tente uma fala mais curta, ou dite em partes."));
            return;
        }
        if (status != 200) {
            finishTool(owner, false, QVariant(), apiError(status, json));
            return;
        }
        finishTool(owner, true, QVariant(json.object().toVariantMap()), QString());
    }, timeoutMs);
}

void AtelierBridge::refreshRecorder()
{
    pollRecorder();
    if (!m_recorderTimer.isActive()) {
        m_recorderTimer.start(RECORDER_POLL_MS);   // para sozinho quando o cérebro diz "parado"
    }
}

void AtelierBridge::stopRecording()
{
    m_recorderTimer.stop();
    callApi("POST", QStringLiteral("/v1/voz2/gravacao/parar"), jsonOf(QJsonObject()), [this](int status, const QJsonDocument& json) {
        refreshRecorder();
        if (status != 200) {
            finishTool(QStringLiteral("recordStop"), false, QVariant(), apiError(status, json));
            return;
        }
        finishTool(QStringLiteral("recordStop"), true, QVariant(json.object().toVariantMap()), QString());
    });
}

void AtelierBridge::cancelRecording()
{
    m_recorderTimer.stop();
    const bool dictation = m_recorder.value("finalidade").toString() == QLatin1String("ditado");
    if (dictation) {
        m_dictationOwner.clear();
    }
    const QString path = dictation ? QStringLiteral("/v1/dictation/gravar/cancelar") : QStringLiteral("/v1/voz2/gravacao/cancelar");
    callApi("POST", path, jsonOf(QJsonObject()), [this](int status, const QJsonDocument& json) {
        if (status == 200) {
            setRecorder(json.object().toVariantMap());
        } else {
            refreshRecorder();
        }
        finishTool(QStringLiteral("recordCancel"), status == 200, QVariant(), status == 200 ? QString() : apiError(status, json));
    });
}

// ------------------------------------------------------------------ ouvir

void AtelierBridge::setPlayer(const QVariantMap& state)
{
    if (state == m_player) {
        return;
    }
    m_player = state;
    emit playerChanged();
}

void AtelierBridge::playAudio(const QVariantMap& body)
{
    callApi("POST", QStringLiteral("/v1/voz2/reproducao/tocar"), QJsonDocument(QJsonObject::fromVariantMap(body)),
            [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            setPlayer({ { "tocando", false } });
            finishTool(QStringLiteral("play"), false, QVariant(), apiError(status, json));
            return;
        }
        setPlayer(json.object().toVariantMap());
        if (m_player.value("tocando").toBool()) {
            m_playerTimer.start(PLAYER_POLL_MS);
        }
        finishTool(QStringLiteral("play"), true, QVariant(m_player), QString());
    });
}

void AtelierBridge::pollPlayer()
{
    if (m_playerPollPending) {
        return;
    }
    m_playerPollPending = true;
    callApi("GET", QString::fromLatin1(PLAYER_STATE_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_playerPollPending = false;
        const QVariantMap state = status == 200 ? json.object().toVariantMap() : QVariantMap { { "tocando", false } };
        setPlayer(state);
        if (!state.value("tocando").toBool()) {
            m_playerTimer.stop();
        }
    });
}

void AtelierBridge::stopAudio()
{
    m_playerTimer.stop();
    callApi("POST", QStringLiteral("/v1/voz2/reproducao/parar"), jsonOf(QJsonObject()), [this](int status, const QJsonDocument& json) {
        setPlayer(status == 200 ? json.object().toVariantMap() : QVariantMap { { "tocando", false } });
    });
}

// ------------------------------------------------------------------ o que a partitura diz no ponto de inserção

QVariantMap AtelierBridge::scoreDefaults() const
{
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        return {};
    }
    Score* score = notation->elements()->msScore();
    if (!score || !score->firstMeasure()) {
        return {};
    }
    // O ponto de inserção: o primeiro compasso selecionado (na primeira pauta selecionada), ou o compasso 1.
    int index = 0;
    staff_idx_t staffIdx = 0;
    SelectionInfo info;
    QString error;
    if (readSelection(notation, false, info, error) && info.firstIdx >= 0) {
        index = info.firstIdx;
        const size_t part = info.tokens.isEmpty() ? 0 : info.tokens.first().toString().mid(1).toULongLong();
        if (part < score->parts().size() && !score->parts()[part]->staves().empty()) {
            staffIdx = score->parts()[part]->staves().front()->idx();
        }
    }
    Measure* measure = score->firstMeasure();
    for (int i = 0; i < index && measure->nextMeasure(); ++i) {
        measure = measure->nextMeasure();
    }
    const Fraction tick = measure->tick();
    const Fraction sig = measure->timesig();
    QVariantMap result;
    result["time_signature"] = QStringLiteral("%1/%2").arg(sig.numerator()).arg(sig.denominator());
    const double bpm = score->tempo(tick).val * 60.0;   // semínimas por minuto, como o MuseScore guarda
    if (bpm > 0 && std::isfinite(bpm)) {
        result["bpm"] = std::round(bpm * 10.0) / 10.0;
    }
    if (Staff* staff = score->staff(staffIdx)) {
        result["key_fifths"] = static_cast<int>(staff->concertKey(tick));   // som real (os instrumentos transpositores mostram outra)
        const KeyMode mode = staff->keySigEvent(tick).mode();
        if (mode == KeyMode::MINOR || mode == KeyMode::AEOLIAN) {
            result["key_mode"] = QStringLiteral("menor");
        } else if (mode == KeyMode::MAJOR || mode == KeyMode::IONIAN) {
            result["key_mode"] = QStringLiteral("maior");
        }
    }
    return result;
}
