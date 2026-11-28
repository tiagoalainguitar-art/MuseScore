/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 *
 * Ferramentas das abas Compor, Biblioteca, Voz e Reaper: um pedido ao cérebro com a seleção e o contexto da partitura,
 * a espera longa (com "processando" e Cancelar), a escolha de uma das opções devolvidas, as marcas de A e B da transição
 * e o acompanhamento das tarefas em segundo plano (indexar a biblioteca, gerar guias).
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <algorithm>

#include <QDir>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSettings>
#include <QUrl>

#include "engraving/dom/instrument.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/part.h"
#include "engraving/dom/score.h"
#include "engraving/dom/staff.h"

#include "notation/inotation.h"
#include "notation/inotationinteraction.h"
#include "notation/inotationselection.h"
#include "notation/notationtypes.h"

using namespace mu::atelier;
using namespace mu::atelier::util;
using namespace mu::engraving;
using namespace mu::notation;

namespace {
constexpr int MARK_MAX_MEASURES = 8;   // o cérebro só lê 8 compassos de cada ponta da transição
const char* const JOB_PATH = "/v1/library/job";

QString measuresText(int first, int last)
{
    return first == last ? QObject::tr("compasso %1").arg(first) : QObject::tr("compassos %1 a %2").arg(first).arg(last);
}
}

// ------------------------------------------------------------------ seleção e contexto

bool AtelierBridge::readSelection(const INotationPtr& notation, bool allIfNone, SelectionInfo& info, QString& error) const
{
    Score* score = notation->elements()->msScore();
    if (!score || score->nmeasures() == 0) {
        error = SELECT_MESSAGE;
        return false;
    }
    info = SelectionInfo();
    info.measureCount = static_cast<int>(score->nmeasures());
    const std::vector<Part*>& parts = score->parts();

    INotationSelectionPtr selection = notation->interaction()->selection();
    INotationSelectionRangePtr range = selection && selection->isRange() ? selection->range() : nullptr;
    const INotationSelectionRange::MeasureRange measures = range ? range->measureRange() : INotationSelectionRange::MeasureRange();

    if (!measures.startMeasure || !measures.endMeasure) {
        if (!allIfNone) {
            error = SELECT_MESSAGE;
            return false;
        }
        // Sem seleção: vale a obra toda, em todas as pautas.
        info.firstIdx = 0;
        info.lastIdx = info.measureCount - 1;
        for (size_t i = 0; i < parts.size(); ++i) {
            info.tokens.append(QStringLiteral("p%1").arg(i));
            info.partNames.append(parts[i]->partName().toQString());
        }
        const Fraction ts = score->firstMeasure()->timesig();
        info.timeSignature = QStringLiteral("%1/%2").arg(ts.numerator()).arg(ts.denominator());
        return true;
    }

    int idx = 0;
    for (const Measure* m = score->firstMeasure(); m; m = m->nextMeasure(), ++idx) {
        if (m == measures.startMeasure) {
            info.firstIdx = idx;
        }
        if (m == measures.endMeasure) {
            info.lastIdx = idx;
        }
    }
    if (info.firstIdx < 0 || info.lastIdx < 0) {
        error = SELECT_MESSAGE;
        return false;
    }

    // Fichas ("p0", "p1"...) das pautas: a posição da pauta na obra.
    for (const Part* selected : range->selectedParts()) {
        for (size_t i = 0; i < parts.size(); ++i) {
            const QString token = QStringLiteral("p%1").arg(i);
            // Um piano tem duas pautas: a mesma parte pode aparecer duas vezes na seleção.
            if (parts[i] == selected && !info.tokens.contains(token)) {
                info.tokens.append(token);
                info.partNames.append(selected->partName().toQString());
            }
        }
    }
    const Fraction ts = measures.startMeasure->timesig();
    info.timeSignature = QStringLiteral("%1/%2").arg(ts.numerator()).arg(ts.denominator());
    return true;
}

QJsonObject AtelierBridge::selectionJson(const INotationPtr& notation, const SelectionInfo& info, QString& error) const
{
    Score* score = notation->elements()->msScore();
    QString musicXml;
    if (!exportMusicXml(notation, musicXml, error)) {
        return {};
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(score);
    QJsonObject json;
    json["musicxml"] = musicXml;
    json["start_measure"] = informativeMeasureNumber(numbers, info.firstIdx);
    json["end_measure"] = informativeMeasureNumber(numbers, info.lastIdx);
    json["start_index"] = info.firstIdx;
    json["end_index"] = info.lastIdx;
    json["parts"] = info.tokens;
    json["whole_score"] = true;
    return json;
}

QJsonArray AtelierBridge::formationJson() const
{
    QJsonArray list;
    for (const QVariant& item : formation()) {
        const QVariantMap map = item.toMap();
        if (map.value("count").toInt() <= 0) {
            continue;   // instrumento com 0 não vai ao cérebro
        }
        QJsonObject entry { { "instrument", map.value("instrument").toString() }, { "count", map.value("count").toInt() } };
        if (map.value("per_staff").toInt() > 0) {
            entry["per_staff"] = map.value("per_staff").toInt();
        }
        list.append(entry);
    }
    return list;
}

QJsonObject AtelierBridge::contextJson(const INotationPtr& notation, const SelectionInfo* info, bool withFormation) const
{
    Score* score = notation->elements()->msScore();
    const std::vector<Part*>& parts = score->parts();

    QJsonArray instruments;
    QJsonArray tokens;
    for (size_t i = 0; i < parts.size(); ++i) {
        const QString sound = parts[i]->instrument()->musicXmlId().toQString();
        instruments.append(sound.isEmpty() ? parts[i]->partName().toQString() : sound);
        tokens.append(QStringLiteral("p%1").arg(i));
    }

    QString timeSignature = info ? info->timeSignature : QString();
    if (timeSignature.isEmpty() && score->firstMeasure()) {
        const Fraction ts = score->firstMeasure()->timesig();
        timeSignature = QStringLiteral("%1/%2").arg(ts.numerator()).arg(ts.denominator());
    }

    QJsonObject context;
    context["title"] = notation->workTitle();
    context["instruments"] = instruments;
    context["parts"] = tokens;
    context["key"] = QString();
    context["time_signature"] = timeSignature;
    context["work_id"] = m_workId;
    context["formation"] = withFormation ? formationJson() : QJsonArray();
    return context;
}

QString AtelierBridge::workTitle() const
{
    INotationPtr notation = globalContext()->currentNotation();
    return notation ? notation->workTitle() : QString();
}

QVariantList AtelierBridge::partList() const
{
    QVariantList list;
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        return list;
    }
    const std::vector<Part*>& parts = notation->elements()->msScore()->parts();
    for (size_t i = 0; i < parts.size(); ++i) {
        list.append(QVariantMap { { "token", QStringLiteral("p%1").arg(i) }, { "name", parts[i]->partName().toQString() } });
    }
    return list;
}

void AtelierBridge::sendCommandToChat(const QString& text, const QString& mode)
{
    setCommand(text);
    setMode(mode);
    emit ideaSentToChat();
}

QString AtelierBridge::autotestEnv(const QString& name) const
{
    return qEnvironmentVariableIsSet("ATELIER_AUTOTEST") ? qEnvironmentVariable(name.toUtf8().constData()) : QString();
}

void AtelierBridge::autotestNote(const QString& line)
{
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        autotestLog(line);
    }
}

void AtelierBridge::showTab(int index)
{
    emit tabRequested(index);
}

void AtelierBridge::showTransition()
{
    emit transitionRequested();
    emit tabRequested(5);
}

void AtelierBridge::selectMeasuresByNumber(int firstNumber, int lastNumber)
{
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        return;
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(notation->elements()->msScore());
    const int first = indexOfNumber(numbers, firstNumber);
    const int last = indexOfNumber(numbers, lastNumber);
    if (first >= 0 && last >= first) {
        selectMeasures(notation, first, last);
    }
}

QString AtelierBridge::selectionText() const
{
    INotationPtr notation = globalContext()->currentNotation();
    SelectionInfo info;
    QString error;
    if (!notation || !readSelection(notation, false, info, error)) {
        return QString();
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(notation->elements()->msScore());
    QString text = measuresText(informativeMeasureNumber(numbers, info.firstIdx), informativeMeasureNumber(numbers, info.lastIdx));
    if (!info.partNames.isEmpty()) {
        text += QStringLiteral(" · ") + info.partNames.join(QStringLiteral(", "));
    }
    return text;
}

QVariantMap AtelierBridge::targetPart() const
{
    INotationPtr notation = globalContext()->currentNotation();
    SelectionInfo info;
    QString error;
    if (!notation || !readSelection(notation, false, info, error) || info.tokens.isEmpty()) {
        return {};
    }
    Score* score = notation->elements()->msScore();
    const QString token = info.tokens.first().toString();
    const size_t index = token.mid(1).toULongLong();
    if (index >= score->parts().size()) {
        return {};
    }
    const Part* part = score->parts()[index];
    // O id do instrumento do MuseScore costuma ser o mesmo do cérebro ("violin", "flute"...); se não for, vai vazio e o
    // cérebro descobre pelo contexto.
    const QString museScoreId = part->instrument()->id().toQString();
    QString brainId;
    for (const QVariant& v : m_instruments) {
        if (v.toMap().value("id").toString() == museScoreId) {
            brainId = museScoreId;
            break;
        }
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(score);
    return QVariantMap { { "token", token },
                         { "name", part->partName().toQString() },
                         { "instrument", brainId },
                         { "staves", static_cast<int>(part->nstaves()) },
                         { "startMeasure", informativeMeasureNumber(numbers, info.firstIdx) },
                         { "startIndex", info.firstIdx } };
}

// ------------------------------------------------------------------ marcas da transição

void AtelierBridge::markTransition(const QString& which)
{
    INotationPtr notation = globalContext()->currentNotation();
    SelectionInfo info;
    QString error;
    if (!notation || !readSelection(notation, false, info, error)) {
        finishTool(QStringLiteral("marks"), false, QVariant(), error.isEmpty() ? tr("Abra uma partitura primeiro.") : error);
        return;
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(notation->elements()->msScore());
    const int first = informativeMeasureNumber(numbers, info.firstIdx);
    const int last = informativeMeasureNumber(numbers, info.lastIdx);
    const QString side = which.toLower() == QLatin1String("b") ? QStringLiteral("b") : QStringLiteral("a");

    // Se a partitura mudou de tamanho depois da outra marca, a outra marca não vale mais.
    if (m_marks.value("measureCount").toInt() != info.measureCount) {
        m_marks.clear();
    }
    m_marks[side] = QVariantMap { { "first", info.firstIdx }, { "last", info.lastIdx },
                                  { "text", measuresText(first, last) } };
    m_marks["measureCount"] = info.measureCount;
    if (side == QLatin1String("a") || !m_marks.contains("parts")) {
        QVariantList parts;
        for (const QJsonValue& token : info.tokens) {
            parts.append(token.toString());
        }
        m_marks["parts"] = parts;
        m_marks["partsText"] = info.partNames.join(QStringLiteral(", "));
    }
    // A ponte vai entre A e B: A antes de B.
    const QVariantMap a = m_marks.value("a").toMap();
    const QVariantMap b = m_marks.value("b").toMap();
    QString notice;
    if (!a.isEmpty() && !b.isEmpty()) {
        if (a.value("last").toInt() >= b.value("first").toInt()) {
            notice = tr("A seção A precisa terminar antes de a seção B começar. Marque de novo.");
        } else {
            const int gap = b.value("first").toInt() - a.value("last").toInt() - 1;
            m_marks["gap"] = gap;
        }
    }
    m_marks["notice"] = notice;
    emit marksChanged();
}

void AtelierBridge::clearMarks()
{
    m_marks.clear();
    emit marksChanged();
}

bool AtelierBridge::transitionIsValid(const INotationPtr& notation, QString& error) const
{
    Score* score = notation->elements()->msScore();
    const QVariantMap a = m_marks.value("a").toMap();
    const QVariantMap b = m_marks.value("b").toMap();
    if (a.isEmpty() || b.isEmpty()) {
        error = tr("Marque o fim da seção A e o começo da seção B (selecione os compassos e toque em Marcar).");
        return false;
    }
    if (m_marks.value("measureCount").toInt() != static_cast<int>(score->nmeasures())) {
        error = tr("A partitura mudou depois de você marcar A e B. Marque de novo.");
        return false;
    }
    if (a.value("last").toInt() >= b.value("first").toInt()) {
        error = tr("A seção A precisa terminar antes de a seção B começar. Marque de novo.");
        return false;
    }
    return true;
}

QJsonObject AtelierBridge::transitionSelection(const INotationPtr& notation, QString& error) const
{
    Score* score = notation->elements()->msScore();
    if (!transitionIsValid(notation, error)) {
        return {};
    }
    const QVariantMap a = m_marks.value("a").toMap();
    const QVariantMap b = m_marks.value("b").toMap();
    // O cérebro só lê 8 compassos de cada ponta: A vale pelos últimos e B pelos primeiros.
    const int aEnd = a.value("last").toInt();
    const int aStart = std::max(a.value("first").toInt(), aEnd - MARK_MAX_MEASURES + 1);
    const int bStart = b.value("first").toInt();
    const int bEnd = std::min(b.value("last").toInt(), bStart + MARK_MAX_MEASURES - 1);
    QString xml;
    if (!exportMusicXml(notation, xml, error)) {
        return {};
    }
    const std::vector<int> numbers = musicXmlMeasureNumbers(score);
    QJsonArray tokens;
    for (const QVariant& token : m_marks.value("parts").toList()) {
        tokens.append(token.toString());
    }
    QJsonObject json;
    json["musicxml"] = xml;
    json["whole_score"] = true;
    json["parts"] = tokens;
    json["a_start_measure"] = informativeMeasureNumber(numbers, aStart);
    json["a_end_measure"] = informativeMeasureNumber(numbers, aEnd);
    json["b_start_measure"] = informativeMeasureNumber(numbers, bStart);
    json["b_end_measure"] = informativeMeasureNumber(numbers, bEnd);
    json["a_start_index"] = aStart;
    json["a_end_index"] = aEnd;
    json["b_start_index"] = bStart;
    json["b_end_index"] = bEnd;
    return json;
}

// ------------------------------------------------------------------ pedido ao cérebro

void AtelierBridge::setToolBusy(bool busy, const QString& label)
{
    if (busy) {
        m_toolSeconds = 0;
        m_toolTimer.start(1000);
    } else if (!m_busy) {
        m_toolTimer.stop();
    }
    if (m_toolBusy != busy || m_toolLabel != label) {
        m_toolBusy = busy;
        m_toolLabel = busy ? label : QString();
        emit toolBusyChanged();
        emit toolSecondsChanged();
    }
    syncWorkBusy();
}

void AtelierBridge::syncWorkBusy()
{
    // Quem muda m_toolReply ou m_jobWatching nem sempre passa por aqui antes: compara com o que o QML viu da última vez.
    if (m_workBusyShown != workBusy()) {
        m_workBusyShown = workBusy();
        emit workBusyChanged();
    }
}

void AtelierBridge::finishTool(const QString& key, bool ok, const QVariant& data, const QString& message)
{
    emit toolFinished(key, ok, data, message);
}

QString AtelierBridge::staleMessage()
{
    return tr("A partitura mudou enquanto eu trabalhava; peça de novo.");
}

AtelierBridge::Stamp AtelierBridge::takeStamp(const INotationPtr& notation) const
{
    Stamp stamp;
    Score* score = notation ? notation->elements()->msScore() : nullptr;
    if (!score) {
        return stamp;
    }
    stamp.valid = true;
    stamp.measures = static_cast<int>(score->nmeasures());
    for (const Part* part : score->parts()) {
        stamp.parts.push_back(part->id().toUint64());
    }
    stamp.undo = notation->undoStack()->currentStateIndex();
    return stamp;
}

bool AtelierBridge::stampMatches(const INotationPtr& notation, const Stamp& stamp) const
{
    if (!stamp.valid || !notation) {
        return false;
    }
    const Stamp now = takeStamp(notation);
    return now.valid && now.measures == stamp.measures && now.parts == stamp.parts && now.undo == stamp.undo;
}

void AtelierBridge::callTool(const QString& key, const QString& verb, const QString& path, const QVariantMap& body,
                             const QVariantMap& options)
{
    const bool busy = options.value("busy").toBool();
    const QString applyMode = options.value("apply").toString();
    // Uma ação longa por vez, do chat ou de qualquer aba: duas propostas ao mesmo tempo se atropelariam na partitura.
    if ((busy || applyMode == QLatin1String("proposal")) && workBusy()) {
        finishTool(key, false, QVariant(), tr("Já há uma ação em andamento. Espere terminar ou toque em Cancelar."));
        return;
    }

    INotationPtr notation = globalContext()->currentNotation();
    const QString selectionMode = options.value("selection").toString();
    const bool needsNotation = !selectionMode.isEmpty() || options.value("musicxml").toBool() || options.value("context").toBool();
    if (needsNotation && !notation) {
        finishTool(key, false, QVariant(), tr("Abra uma partitura primeiro."));
        return;
    }

    // 1) Confere tudo o que dá para conferir ANTES de mexer em qualquer coisa (aceitar a proposta pendente é mexer).
    QString error;
    SelectionInfo info;
    bool haveInfo = false;
    const QString selectionField = options.value("selectionField", QStringLiteral("selection")).toString();
    if (selectionMode == QLatin1String("range") || selectionMode == QLatin1String("all")) {
        if (!readSelection(notation, selectionMode == QLatin1String("all"), info, error)) {
            finishTool(key, false, QVariant(), error);
            return;
        }
        if (options.value("allParts").toBool()) {
            // Os compassos selecionados em todas as pautas (o baixo e a bateria da big band leem os kicks de todos os sopros).
            const std::vector<Part*>& parts = notation->elements()->msScore()->parts();
            info.tokens = QJsonArray();
            info.partNames.clear();
            for (size_t i = 0; i < parts.size(); ++i) {
                info.tokens.append(QStringLiteral("p%1").arg(i));
            }
        }
        haveInfo = true;
    } else if (selectionMode == QLatin1String("region")) {
        // Uma passagem dada por posições (a de uma versão guardada): todas as pautas, ou as fichas dadas em "parts".
        Score* score = notation->elements()->msScore();
        const int total = static_cast<int>(score->nmeasures());
        info.firstIdx = options.value("first").toInt();
        info.lastIdx = options.value("last").toInt();
        if (info.firstIdx < 0 || info.lastIdx < info.firstIdx || info.lastIdx >= total) {
            finishTool(key, false, QVariant(), tr("A partitura de agora tem menos compassos do que a passagem guardada (ela ia do compasso %1 ao %2).")
                       .arg(info.firstIdx + 1).arg(info.lastIdx + 1));
            return;
        }
        for (const QVariant& token : options.value("parts").toList()) {
            const size_t index = token.toString().mid(1).toULongLong();
            if (index < score->parts().size()) {
                info.tokens.append(token.toString());
            }
        }
        if (info.tokens.isEmpty()) {
            for (size_t i = 0; i < score->parts().size(); ++i) {
                info.tokens.append(QStringLiteral("p%1").arg(i));
            }
        }
        info.measureCount = total;
        haveInfo = true;
    } else if (selectionMode == QLatin1String("transition") && !transitionIsValid(notation, error)) {
        finishTool(key, false, QVariant(), error);
        return;
    }

    // 2) Como no chat: o que foi aceito antes ganha a versão final, e uma proposta pendente é aceita antes de a próxima chegar.
    if (applyMode == QLatin1String("proposal")) {
        finalizeLearning();
        if (m_hasProposal) {
            acceptProposal();
        }
        m_helloRequest = false;
    }

    // 3) Monta o pedido (exporta a partitura). O texto do pedido anterior sai da tela.
    if (busy && !m_hasProposal) {
        setExplanation(QString());
    }
    QJsonObject json = QJsonObject::fromVariantMap(body);
    if (haveInfo) {
        const QJsonObject selection = selectionJson(notation, info, error);
        if (selection.isEmpty()) {
            finishTool(key, false, QVariant(), error);
            return;
        }
        json[selectionField] = selection;
    } else if (selectionMode == QLatin1String("transition")) {
        const QJsonObject selection = transitionSelection(notation, error);
        if (selection.isEmpty()) {
            finishTool(key, false, QVariant(), error);
            return;
        }
        json[selectionField] = selection;
    }
    if (options.value("musicxml").toBool()) {
        QString xml;
        if (!exportMusicXml(notation, xml, error)) {
            finishTool(key, false, QVariant(), error);
            return;
        }
        json[QStringLiteral("musicxml")] = xml;
    }
    if (options.value("context").toBool()) {
        json[QStringLiteral("context")] = contextJson(notation, haveInfo ? &info : nullptr, options.value("formation").toBool() && m_mode == MODE_ORCHESTRATE);
    }
    const Stamp stamp = takeStamp(notation);
    if (options.value("options").toBool()) {
        m_optionsStamp = stamp;   // a escolha de uma das opções só vale se a partitura continuar como estava
    }

    const int timeoutMs = options.value("timeout", TOOL_TIMEOUT_MS).toInt();
    QNetworkRequest request(QUrl(m_brainUrl + path));
    request.setTransferTimeout(timeoutMs);

    QNetworkReply* reply = nullptr;
    if (verb == "GET") {
        reply = m_network.get(request);
    } else if (verb == "DELETE") {
        reply = m_network.deleteResource(request);
    } else {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        const QByteArray data = QJsonDocument(json).toJson(QJsonDocument::Compact);
        if (verb == "PATCH") {
            reply = m_network.sendCustomRequest(request, QByteArrayLiteral("PATCH"), data);
        } else {
            reply = verb == "PUT" ? m_network.put(request, data) : m_network.post(request, data);
        }
    }

    if (busy) {
        m_toolReply = reply;
        m_toolCancelled = false;
        setToolBusy(true, options.value("label").toString());
    }
    const INotationWeakPtr weakNotation = notation;
    const QString timeoutMessage = options.value("timeoutMessage").toString();   // a tela pode dizer o que fazer (o ditado, por exemplo)
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, applyMode, busy, timeoutMs, weakNotation, stamp, timeoutMessage]() {
        if (!timeoutMessage.isEmpty() && reply->error() == QNetworkReply::TimeoutError) {
            reply->deleteLater();
            if (busy && m_toolReply == reply) {
                m_toolReply = nullptr;
                setToolBusy(false);
            }
            finishTool(key, false, QVariant(), timeoutMessage);
            return;
        }
        onToolReply(reply, key, applyMode, busy, timeoutMs, weakNotation, stamp);
    });
}

void AtelierBridge::onToolReply(QNetworkReply* reply, const QString& key, const QString& applyMode, bool busy, int timeoutMs,
                                const INotationWeakPtr& weakNotation, const Stamp& stamp)
{
    reply->deleteLater();
    bool cancelled = false;
    if (busy) {
        cancelled = m_toolCancelled && m_toolReply == reply;
        if (m_toolReply == reply) {
            m_toolReply = nullptr;
            setToolBusy(false);
        }
        refreshUsage();
    }

    if (cancelled || reply->error() == QNetworkReply::OperationCanceledError) {
        finishTool(key, false, QVariant(), tr("Cancelado. O cérebro pode terminar o pedido sozinho, mas o resultado não será usado."));
        return;
    }
    if (reply->error() == QNetworkReply::TimeoutError) {
        finishTool(key, false, QVariant(),
                   tr("O cérebro demorou mais de %1 segundos. Tente de novo, com menos compassos ou menos instrumentos.").arg(timeoutMs / 1000));
        return;
    }

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
    if (status != 200) {
        finishTool(key, false, QVariant(), apiError(status, doc));
        return;
    }

    const QVariant data = doc.isArray() ? QVariant(doc.array().toVariantList()) : QVariant(doc.object().toVariantMap());
    if (applyMode == QLatin1String("proposal") && doc.isObject() && doc.object().contains(QStringLiteral("operations"))) {
        INotationPtr notation = weakNotation.lock();
        if (!stampMatches(notation, stamp)) {
            setExplanation(staleMessage());
            finishTool(key, false, data, staleMessage());
            return;
        }
        const bool applied = presentProposal(notation, doc.object());
        finishTool(key, applied, data, m_explanation);
        return;
    }
    finishTool(key, true, data, QString());
}

void AtelierBridge::cancelWork()
{
    if (m_busy) {
        cancelRequest();
    } else {
        cancelTool();
    }
}

void AtelierBridge::cancelTool()
{
    if (m_jobWatching) {
        m_jobWatching = false;
        m_jobTimer.stop();
        setToolBusy(false);
        QVariantMap job = m_libraryJob;
        job["rodando"] = false;
        setLibraryJob(job);
        finishTool(QStringLiteral("job"), false, QVariant(),
                   tr("Parei de esperar. O cérebro pode continuar trabalhando em segundo plano."));
        return;
    }
    if (!m_toolReply) {
        return;
    }
    m_toolCancelled = true;
    m_toolReply->abort();
}

bool AtelierBridge::applyOption(const QVariantMap& proposal)
{
    const auto refuse = [this](const QString& message) {
        setExplanation(message);
        finishTool(QStringLiteral("option"), false, QVariant(), message);
        return false;
    };
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        return refuse(tr("Abra uma partitura primeiro."));
    }
    if (workBusy()) {
        return refuse(tr("Já há uma ação em andamento. Espere terminar ou toque em Cancelar."));
    }
    if (!stampMatches(notation, m_optionsStamp)) {
        return refuse(staleMessage());
    }
    finalizeLearning();
    if (m_hasProposal) {
        acceptProposal();
    }
    m_helloRequest = false;
    return presentProposal(notation, QJsonObject::fromVariantMap(proposal));
}

// ------------------------------------------------------------------ lembrar a aba e a parte de cada aba

int AtelierBridge::savedTab() const
{
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        return 0;
    }
    return QSettings().value(QStringLiteral("atelier/nav/tab"), 0).toInt();
}

int AtelierBridge::savedSection(int tab) const
{
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        return 0;
    }
    return QSettings().value(QStringLiteral("atelier/nav/section%1").arg(tab), 0).toInt();
}

void AtelierBridge::saveNav(int tab, int section)
{
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        return;   // o teste automático não mexe nas configurações do compositor
    }
    QSettings settings;
    settings.setValue(QStringLiteral("atelier/nav/tab"), tab);
    settings.setValue(QStringLiteral("atelier/nav/section%1").arg(tab), section);
}

// ------------------------------------------------------------------ arquivos, pastas e perfil

QString AtelierBridge::chooseFile(const QString& title, const QStringList& filters)
{
    std::vector<std::string> filter;
    for (const QString& f : filters) {
        filter.push_back(f.toStdString());
    }
    return interactive()->selectOpeningFileSync(title.toStdString(), muse::io::path_t(), filter).toQString();
}

QString AtelierBridge::chooseFolder(const QString& title)
{
    return interactive()->selectDirectory(title.toStdString(), muse::io::path_t()).toQString();
}

void AtelierBridge::openFolder(const QString& path)
{
    if (path.isEmpty()) {
        return;
    }
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        autotestLog(QStringLiteral("  [abriria a pasta] ") + path);   // o teste automático não abre janelas do Explorer
        return;
    }
    interactive()->revealInFileBrowser(muse::io::path_t(path));
}

void AtelierBridge::chooseLibraryFolder()
{
    const muse::io::path_t chosen = interactive()->selectDirectory(tr("Escolha a pasta da biblioteca (livros, partituras e as suas obras)").toStdString(),
                                                                   muse::io::path_t(m_libraryFolder));
    if (!chosen.empty()) {
        setLibraryFolder(chosen.toQString());
    }
}

void AtelierBridge::setLibraryFolder(const QString& path)
{
    QJsonObject body;
    const QString trimmed = path.trimmed();
    body.insert(QStringLiteral("pasta_biblioteca"), trimmed.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QDir::toNativeSeparators(trimmed)));
    callApi("PUT", QStringLiteral("/v1/config"), jsonOf(body), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            finishTool(QStringLiteral("pasta"), false, QVariant(), apiError(status, json));
            return;
        }
        m_libraryFolder = json.object().value(QStringLiteral("pasta_biblioteca")).toString();
        emit foldersChanged();
        finishTool(QStringLiteral("pasta"), true, QVariant(json.object().toVariantMap()),
                   m_libraryFolder.isEmpty() ? tr("Pasta da biblioteca tirada.") : tr("Pasta da biblioteca escolhida."));
    });
}

void AtelierBridge::setProfile(const QString& id)
{
    if (m_workId.isEmpty()) {
        finishTool(QStringLiteral("perfil"), false, QVariant(), tr("Abra uma partitura primeiro."));
        return;
    }
    const QString work = m_workId;
    callApi("PUT", QStringLiteral("/v1/notebook/profile"), jsonOf({ { "work", work }, { "profile", id } }),
            [this, work, id](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            m_claimingBigband = false;   // outra obra ficou aberta: a próxima leitura desta tenta de novo
            return;
        }
        if (status != 200) {
            m_claimingBigband = false;
            finishTool(QStringLiteral("perfil"), false, QVariant(), apiError(status, json));
            return;
        }
        noteNotebookWrite();
        m_profile = id;
        emit profileChanged();
        if (m_claimingBigband && id == QLatin1String("bigband")) {
            m_claimingBigband = false;
            qunsetenv("ATELIER_BIGBAND_NOVA");   // só agora: se a gravação do tipo falhasse, a próxima abertura tentaria de novo
        }
        finishTool(QStringLiteral("perfil"), true, QVariant(), QString());
    });
}

// ------------------------------------------------------------------ tarefas em segundo plano (biblioteca)

void AtelierBridge::setLibraryJob(const QVariantMap& job)
{
    m_libraryJob = job;
    emit libraryJobChanged();
}

void AtelierBridge::startJob(const QString& path, const QVariantMap& body)
{
    if (workBusy()) {
        if (!path.isEmpty()) {   // só olhar o que já está rodando (path vazio) não é um pedido novo: não reclama
            finishTool(QStringLiteral("job"), false, QVariant(), tr("Já há uma ação em andamento. Espere terminar ou toque em Cancelar."));
        }
        return;
    }
    const auto watch = [this]() {
        m_jobWatching = true;
        m_jobPollPending = false;
        m_jobFailures = 0;
        setToolBusy(true, tr("Trabalhando na biblioteca"));
        if (!m_jobTimer.isActive()) {
            m_jobTimer.start(1000);
        }
        pollLibraryJob();
    };
    if (path.isEmpty()) {   // só acompanhar uma tarefa que já está rodando
        callApi("GET", QString::fromLatin1(JOB_PATH), QJsonDocument(), [this, watch](int status, const QJsonDocument& json) {
            if (status == 200) {
                setLibraryJob(json.object().toVariantMap());
                if (json.object().value(QStringLiteral("rodando")).toBool()) {
                    watch();
                }
            }
        });
        return;
    }
    callApi("POST", path, QJsonDocument(QJsonObject::fromVariantMap(body)), [this, watch](int status, const QJsonDocument& json) {
        if (status != 200) {
            finishTool(QStringLiteral("job"), false, QVariant(), apiError(status, json));
            return;
        }
        setLibraryJob(json.object().toVariantMap());
        watch();
    });
}

void AtelierBridge::pollLibraryJob()
{
    if (!m_jobWatching || m_jobPollPending) {   // uma consulta de cada vez
        return;
    }
    m_jobPollPending = true;
    callApi("GET", QString::fromLatin1(JOB_PATH), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_jobPollPending = false;
        if (!m_jobWatching) {
            return;
        }
        if (status != 200) {
            // O cérebro não respondeu desta vez: tenta de novo no próximo tique, mas não para sempre.
            if (++m_jobFailures >= MAX_JOB_FAILURES) {
                m_jobWatching = false;
                m_jobTimer.stop();
                setToolBusy(false);
                finishTool(QStringLiteral("job"), false, QVariant(), apiError(status, json) + QLatin1Char(' ') + tr("Parei de acompanhar a tarefa."));
            }
            return;
        }
        m_jobFailures = 0;
        const QJsonObject job = json.object();
        setLibraryJob(job.toVariantMap());
        const int done = job.value(QStringLiteral("feito")).toInt();
        const int total = job.value(QStringLiteral("total")).toInt();
        const QString current = job.value(QStringLiteral("atual")).toString();
        const QString what = job.value(QStringLiteral("tipo")).toString() == QLatin1String("guia") ? tr("Escrevendo o guia") : tr("Lendo a biblioteca");
        m_toolLabel = total > 0 ? tr("%1: %2 de %3").arg(what).arg(done).arg(total) : what;
        if (!current.isEmpty()) {
            m_toolLabel += QStringLiteral(" · ") + current;
        }
        emit toolBusyChanged();
        emit workBusyChanged();   // workLabel muda junto
        if (job.value(QStringLiteral("rodando")).toBool()) {
            return;
        }
        m_jobWatching = false;
        m_jobTimer.stop();
        setToolBusy(false);
        refreshUsage();
        const QString failure = job.value(QStringLiteral("erro")).toString();
        finishTool(QStringLiteral("job"), failure.isEmpty(), QVariant(job.toVariantMap()), failure);
    });
}
