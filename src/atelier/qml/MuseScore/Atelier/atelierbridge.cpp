/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#include "atelierbridge.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QUrl>

#include "draw/types/color.h"
#include "io/buffer.h"

#include "engraving/dom/chord.h"
#include "engraving/dom/engravingitem.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/part.h"
#include "engraving/dom/score.h"
#include "engraving/dom/segment.h"
#include "engraving/dom/select.h"
#include "engraving/dom/staff.h"
#include "engraving/rw/xmlreader.h"

#include "notation/imasternotation.h"
#include "notation/inotation.h"
#include "notation/inotationinteraction.h"
#include "notation/inotationparts.h"
#include "notation/inotationselection.h"
#include "notation/notationtypes.h"
#include "project/inotationproject.h"
#include "project/inotationwriter.h"

using namespace mu::atelier;
using namespace mu::engraving;
using namespace mu::notation;

namespace {
//! A cor das notas de uma proposta ainda não aceita.
const muse::draw::Color PROPOSAL_COLOR(0xC0, 0x39, 0x2B);

const QString SELECT_MESSAGE = QObject::tr("Selecione pelo menos um compasso com notas.");

//! O número que o exportador de MusicXML dá a cada compasso (a mesma conta que ele faz).
//! 0 = compasso de anacruse, -1 = outro compasso irregular.
std::vector<int> musicXmlMeasureNumbers(const Score* score)
{
    std::vector<int> numbers;
    int measureNo = 1;
    int irregularNo = 1;
    for (const Measure* m = score->firstMeasure(); m; m = m->nextMeasure()) {
        measureNo += m->noOffset();
        if ((irregularNo + measureNo) == 2 && m->irregular()) {
            numbers.push_back(0);
        } else if (m->irregular()) {
            numbers.push_back(-1);
            ++irregularNo;
        } else {
            numbers.push_back(measureNo++);
        }
    }
    return numbers;
}

int indexOfNumber(const std::vector<int>& numbers, int number)
{
    for (size_t i = 0; i < numbers.size(); ++i) {
        if (numbers[i] == number) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

std::vector<Note*> notesOf(Segment* segment, track_idx_t firstTrack, track_idx_t lastTrackExclusive)
{
    std::vector<Note*> notes;
    for (track_idx_t track = firstTrack; track < lastTrackExclusive; ++track) {
        EngravingItem* e = segment->element(track);
        if (e && e->isChord()) {
            for (Note* n : toChord(e)->notes()) {
                notes.push_back(n);
            }
        }
    }
    return notes;
}
}

AtelierBridge::AtelierBridge(QObject* parent)
    : QObject(parent), muse::Contextable(muse::iocCtxForQmlObject(this))
{
    // O cérebro só existe neste computador: nunca passar por proxy.
    m_network.setProxy(QNetworkProxy::NoProxy);

    m_brainUrl = qEnvironmentVariable("ATELIER_BRAIN_URL", QStringLiteral("http://127.0.0.1:8765"));

    m_pollTimer.setInterval(POLL_INTERVAL_MS);
    connect(&m_pollTimer, &QTimer::timeout, this, &AtelierBridge::refreshHealth);
    m_pollTimer.start();

    QTimer::singleShot(0, this, &AtelierBridge::refreshHealth);

    globalContext()->currentNotationChanged().onNotify(this, [this]() {
        if (m_hasProposal && m_proposalNotation.lock() != globalContext()->currentNotation()) {
            forgetProposal();   // trocou de partitura: a proposta continua lá, mas deixa de ser acompanhada
        }
        watchNotation();
    });
    watchNotation();

    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        QTimer::singleShot(12000, this, &AtelierBridge::startAutotest);
    }
}

// ------------------------------------------------------------------ conexão

QString AtelierBridge::statusText() const
{
    if (m_connected) {
        return m_model.isEmpty()
               ? tr("Cérebro conectado")
               : tr("Cérebro conectado (%1)").arg(m_model);
    }
    return tr("Cérebro desligado. Abra o Atelier pelo atalho que liga o cérebro.");
}

void AtelierBridge::setCommand(const QString& command)
{
    if (m_command == command) {
        return;
    }
    m_command = command;
    emit commandChanged();
}

void AtelierBridge::setConnected(bool connected, const QString& model)
{
    if (m_connected == connected && m_model == model) {
        return;
    }
    m_connected = connected;
    m_model = model;
    emit connectedChanged();
}

void AtelierBridge::setExplanation(const QString& text)
{
    if (m_explanation == text) {
        return;
    }
    m_explanation = text;
    emit explanationChanged();
}

void AtelierBridge::setBusy(bool busy)
{
    if (m_busy == busy) {
        return;
    }
    m_busy = busy;
    emit busyChanged();
}

void AtelierBridge::setHasProposal(bool has)
{
    if (m_hasProposal == has) {
        return;
    }
    m_hasProposal = has;
    emit hasProposalChanged();
}

void AtelierBridge::refreshHealth()
{
    if (m_healthRequestRunning) {
        return;
    }
    m_healthRequestRunning = true;

    QNetworkRequest request(QUrl(m_brainUrl + QStringLiteral("/health")));
    request.setTransferTimeout(HEALTH_TIMEOUT_MS);

    QNetworkReply* reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onHealthFinished(reply); });
}

void AtelierBridge::onHealthFinished(QNetworkReply* reply)
{
    m_healthRequestRunning = false;
    reply->deleteLater();

    if (reply->error() != QNetworkReply::NoError) {
        setConnected(false);
        return;
    }

    const QJsonObject json = QJsonDocument::fromJson(reply->readAll()).object();
    if (json.value(QStringLiteral("status")).toString() == QLatin1String("ok")) {
        setConnected(true, json.value(QStringLiteral("model")).toString());
    } else {
        setConnected(false);
    }
}

// ------------------------------------------------------------------ envio da seleção

QJsonObject AtelierBridge::buildRequest(const INotationPtr& notation, QString& error) const
{
    Score* score = notation->elements()->msScore();
    INotationSelectionPtr selection = notation->interaction()->selection();
    if (!score || !selection || !selection->isRange()) {
        error = SELECT_MESSAGE;
        return {};
    }

    INotationSelectionRangePtr range = selection->range();
    const INotationSelectionRange::MeasureRange measures = range ? range->measureRange() : INotationSelectionRange::MeasureRange();
    if (!measures.startMeasure || !measures.endMeasure) {
        error = SELECT_MESSAGE;
        return {};
    }

    // Número de cada compasso, do jeito que o MusicXML numera.
    const std::vector<int> numbers = musicXmlMeasureNumbers(score);
    int firstIdx = -1;
    int lastIdx = -1;
    int idx = 0;
    for (const Measure* m = score->firstMeasure(); m; m = m->nextMeasure(), ++idx) {
        if (m == measures.startMeasure) {
            firstIdx = idx;
        }
        if (m == measures.endMeasure) {
            lastIdx = idx;
        }
    }
    if (firstIdx < 0 || lastIdx < 0) {
        error = SELECT_MESSAGE;
        return {};
    }
    // Compasso de anacruse (número 0) ou irregular (sem número): a posição é que vale; o número é só informativo.
    const auto informativeNumber = [&numbers](int index) { return numbers[index] > 0 ? numbers[index] : index + 1; };

    // Fichas ("p0", "p1"...) das pautas: a posição da pauta na obra.
    const std::vector<Part*>& parts = score->parts();
    QJsonArray selectedTokens;
    for (const Part* selected : range->selectedParts()) {
        for (size_t i = 0; i < parts.size(); ++i) {
            const QString token = QStringLiteral("p%1").arg(i);
            // Um piano tem duas pautas: a mesma parte pode aparecer duas vezes na seleção.
            if (parts[i] == selected && !selectedTokens.contains(token)) {
                selectedTokens.append(token);
            }
        }
    }

    QJsonArray instruments;
    QJsonArray tokens;
    for (size_t i = 0; i < parts.size(); ++i) {
        const Part* part = parts[i];
        QString sound = part->instrument()->musicXmlId().toQString();
        instruments.append(sound.isEmpty() ? part->partName().toQString() : sound);
        tokens.append(QStringLiteral("p%1").arg(i));
    }

    // A obra inteira é exportada pelo exportador do próprio MuseScore; o cérebro recorta a seleção.
    muse::io::Buffer buffer;
    buffer.open(muse::io::IODevice::WriteOnly);
    project::INotationWriterPtr writer = writers()->writer("musicxml");
    if (!writer) {
        error = tr("Não encontrei o exportador de MusicXML do MuseScore.");
        return {};
    }
    const muse::Ret ret = writer->write(notation, buffer);
    if (!ret) {
        error = tr("Não consegui exportar a partitura para MusicXML.");
        return {};
    }
    buffer.close();

    const Fraction ts = measures.startMeasure->timesig();

    QJsonObject selectionJson;
    selectionJson["musicxml"] = QString::fromUtf8(buffer.data().toQByteArray());
    selectionJson["start_measure"] = informativeNumber(firstIdx);
    selectionJson["end_measure"] = informativeNumber(lastIdx);
    selectionJson["start_index"] = firstIdx;
    selectionJson["end_index"] = lastIdx;
    selectionJson["parts"] = selectedTokens;
    selectionJson["whole_score"] = true;

    QJsonObject contextJson;
    contextJson["title"] = notation->workTitle();
    contextJson["instruments"] = instruments;
    contextJson["parts"] = tokens;
    contextJson["key"] = QString();
    contextJson["time_signature"] = QStringLiteral("%1/%2").arg(ts.numerator()).arg(ts.denominator());

    QJsonObject body;
    body["command"] = m_command.trimmed();
    body["funcao"] = QStringLiteral("orquestrar");
    body["selection"] = selectionJson;
    body["context"] = contextJson;
    return body;
}

void AtelierBridge::sendSelection()
{
    if (m_busy) {
        return;
    }

    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        setExplanation(tr("Abra uma partitura primeiro."));
        return;
    }
    if (m_command.trimmed().isEmpty()) {
        setExplanation(tr("Escreva o que você quer pedir."));
        return;
    }

    // Enviar de novo com uma proposta pendente aceita a pendente.
    if (m_hasProposal) {
        acceptProposal();
    }

    QString error;
    const QJsonObject body = buildRequest(notation, error);
    if (body.isEmpty()) {
        setExplanation(error);
        return;
    }

    QNetworkRequest request(QUrl(m_brainUrl + QStringLiteral("/v1/proposal")));
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setTransferTimeout(PROPOSAL_TIMEOUT_MS);

    m_cancelRequested = false;
    m_proposalNotation = notation;
    setBusy(true);
    setExplanation(tr("Pedindo ao cérebro... pode levar alguns minutos. Você pode cancelar."));

    m_proposalReply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    QNetworkReply* reply = m_proposalReply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onProposalFinished(reply); });
}

void AtelierBridge::cancelRequest()
{
    if (!m_proposalReply) {
        return;
    }
    m_cancelRequested = true;
    m_proposalReply->abort();
}

void AtelierBridge::onProposalFinished(QNetworkReply* reply)
{
    reply->deleteLater();
    m_proposalReply = nullptr;
    setBusy(false);

    if (m_cancelRequested) {
        m_proposalNotation.reset();
        setExplanation(tr("Pedido cancelado."));
        return;
    }

    if (reply->error() == QNetworkReply::TimeoutError) {
        m_proposalNotation.reset();
        setExplanation(tr("O cérebro demorou demais. Tente de novo, com menos compassos ou menos instrumentos."));
        return;
    }

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray bytes = reply->readAll();
    const QJsonObject json = QJsonDocument::fromJson(bytes).object();

    if (status == 0) {
        m_proposalNotation.reset();
        setExplanation(tr("Não consegui falar com o cérebro. Abra o Atelier pelo atalho que liga o cérebro."));
        return;
    }
    if (status != 200) {
        m_proposalNotation.reset();
        const QString message = json.value(QStringLiteral("erro")).toString();
        setExplanation(message.isEmpty() ? tr("O cérebro respondeu com erro (%1).").arg(status) : message);
        return;
    }

    INotationPtr notation = m_proposalNotation.lock();
    if (!notation || notation != globalContext()->currentNotation()) {
        m_proposalNotation.reset();
        setExplanation(tr("Você trocou de partitura enquanto o cérebro respondia. Envie de novo."));
        return;
    }

    QString error;
    if (!applyProposal(notation, json, error)) {
        m_proposalNotation.reset();
        setExplanation(tr("Não consegui aplicar a proposta na partitura: %1").arg(error));
        return;
    }
    // Tira a seleção para o vermelho da proposta aparecer (notas selecionadas ficam azuis).
    notation->interaction()->clearSelection();

    // Texto do painel: explicação, referências e avisos.
    QString text = json.value(QStringLiteral("explanation")).toString().trimmed();
    const QJsonArray references = json.value(QStringLiteral("references")).toArray();
    if (!references.isEmpty()) {
        text += tr("\n\nReferências:");
        for (const QJsonValue& v : references) {
            const QJsonObject r = v.toObject();
            QString line = r.value(QStringLiteral("technique")).toString() + QStringLiteral(" — ") + r.value(QStringLiteral("work")).toString();
            const QString location = r.value(QStringLiteral("location")).toString();
            if (!location.isEmpty()) {
                line += QStringLiteral(", ") + location;
            }
            text += QStringLiteral("\n• ") + line;
        }
    }
    const QJsonArray warnings = json.value(QStringLiteral("warnings")).toArray();
    if (!warnings.isEmpty()) {
        text += tr("\n\nAvisos:");
        for (const QJsonValue& w : warnings) {
            text += QStringLiteral("\n• ") + w.toString();
        }
    }
    setExplanation(text.isEmpty() ? tr("Proposta aplicada em vermelho.") : text);
}

// ------------------------------------------------------------------ aplicar a proposta

bool AtelierBridge::applyProposal(const INotationPtr& notation, const QJsonObject& proposal, QString& error)
{
    Score* score = notation->elements()->msScore();
    INotationUndoStackPtr undo = notation->undoStack();
    if (!score || !undo) {
        error = tr("A partitura não está disponível.");
        return false;
    }

    const QJsonArray operations = proposal.value(QStringLiteral("operations")).toArray();
    if (operations.isEmpty()) {
        error = tr("A proposta veio sem nenhuma alteração.");
        return false;
    }

    static const QRegularExpression tokenPattern(QStringLiteral("^p(\\d+)$"));
    const size_t startIdx = undo->currentStateIndex();
    m_applying = true;

    bool ok = true;
    Part* lastAdded = nullptr;
    for (const QJsonValue& value : operations) {
        const QJsonObject op = value.toObject();
        const QString kind = op.value(QStringLiteral("op")).toString();

        if (kind == QLatin1String("add_part")) {
            lastAdded = addPart(notation, op.value(QStringLiteral("musescore_instrument")).toString(), error);
            if (!lastAdded) {
                ok = false;
                break;
            }
        } else if (kind == QLatin1String("replace_region")) {
            Part* target = lastAdded;
            const QRegularExpressionMatch match = tokenPattern.match(op.value(QStringLiteral("part")).toString());
            if (match.hasMatch()) {
                const size_t index = match.captured(1).toULongLong();
                target = index < score->parts().size() ? score->parts()[index] : nullptr;
            }
            if (!target) {
                error = tr("Não achei a pauta de destino da proposta.");
                ok = false;
                break;
            }
            int firstIdx = 0;
            int lastIdx = 0;
            if (op.value(QStringLiteral("start_index")).isDouble() && op.value(QStringLiteral("end_index")).isDouble()) {
                firstIdx = op.value(QStringLiteral("start_index")).toInt();
                lastIdx = op.value(QStringLiteral("end_index")).toInt();
            } else {
                // Proposta sem posições: usa os números dos compassos.
                const std::vector<int> numbers = musicXmlMeasureNumbers(score);
                firstIdx = indexOfNumber(numbers, op.value(QStringLiteral("start_measure")).toInt());
                lastIdx = indexOfNumber(numbers, op.value(QStringLiteral("end_measure")).toInt());
            }
            if (!replaceRegion(notation, target, firstIdx, lastIdx,
                               op.value(QStringLiteral("musicxml")).toString().toUtf8(), error)) {
                ok = false;
                break;
            }
        } else {
            error = tr("A proposta tem uma operação desconhecida (%1).").arg(kind);
            ok = false;
            break;
        }
    }

    if (ok) {
        // Tudo vira UMA ação de desfazer (Ctrl+Z desfaz a proposta inteira).
        undo->mergeCommands(startIdx);
    } else {
        // Desfaz o que já tinha sido aplicado, para não deixar a partitura pela metade.
        size_t guard = undo->currentStateIndex() - startIdx;
        while (guard-- > 0 && undo->currentStateIndex() > startIdx) {
            notation->interaction()->undo();
        }
    }

    m_applying = false;
    if (ok) {
        m_proposalNotation = notation;
        m_stateIndexAfterProposal = undo->currentStateIndex();
        setHasProposal(true);
    }
    return ok;
}

Part* AtelierBridge::addPart(const INotationPtr& notation, const QString& museScoreInstrumentId, QString& error)
{
    Score* score = notation->elements()->msScore();
    if (museScoreInstrumentId.isEmpty()) {
        error = tr("O cérebro pediu um instrumento que o MuseScore não conhece.");
        return nullptr;
    }

    const InstrumentTemplate& instrumentTemplate = instrumentsRepository()->instrumentTemplate(muse::String::fromQString(museScoreInstrumentId));
    if (instrumentTemplate.id.isEmpty()) {
        error = tr("O MuseScore não conhece o instrumento '%1'.").arg(museScoreInstrumentId);
        return nullptr;
    }

    // Mesmo caminho do painel "Instrumentos": as pautas que já existem ficam como estão e a nova entra no fim.
    PartInstrumentList list;
    for (const Part* part : score->parts()) {
        PartInstrument existing;
        existing.partId = part->id();
        existing.isExistingPart = true;
        existing.isSoloist = part->soloist();
        list.push_back(existing);
    }
    PartInstrument added;
    added.instrumentTemplate = instrumentTemplate;
    added.isExistingPart = false;
    list.push_back(added);

    const size_t before = score->parts().size();
    INotationPartsPtr parts = notation->parts();
    parts->setParts(list, parts->scoreOrder());

    if (score->parts().size() != before + 1) {
        error = tr("Não consegui acrescentar a pauta '%1'.").arg(museScoreInstrumentId);
        return nullptr;
    }
    return score->parts().back();
}

bool AtelierBridge::replaceRegion(const INotationPtr& notation, Part* part, int firstIdx, int lastIdx,
                                  const QByteArray& musicXml, QString& error)
{
    Score* score = notation->elements()->msScore();

    if (firstIdx < 0 || lastIdx < firstIdx || lastIdx >= static_cast<int>(score->nmeasures()) || part->staves().empty()) {
        error = tr("Não achei os compassos %1 a %2 na partitura.").arg(firstIdx + 1).arg(lastIdx + 1);
        return false;
    }

    // 1) Lê o MusicXML da proposta numa partitura temporária (o mesmo importador do MuseScore).
    QTemporaryFile file(QDir::temp().filePath(QStringLiteral("atelier-XXXXXX.musicxml")));
    if (!file.open() || file.write(musicXml) != musicXml.size()) {
        error = tr("Não consegui criar o arquivo temporário da proposta.");
        return false;
    }
    file.close();

    project::INotationProjectPtr temp = projectCreator()->newProject(iocContext());
    const muse::Ret loaded = temp->load(muse::io::path_t(file.fileName()));
    if (!loaded) {
        error = tr("Não consegui ler a proposta do cérebro (MusicXML).");
        return false;
    }
    Score* source = temp->masterNotation()->notation()->elements()->msScore();
    source->cmdSelectAll();
    if (!source->selection().isRange() || !source->selection().canCopy()) {
        error = tr("A proposta do cérebro veio vazia.");
        return false;
    }
    const muse::ByteArray clip = source->selection().mimeData();

    // 2) Cola no lugar, trocando os compassos da pauta, e pinta as notas novas.
    Measure* firstMeasure = score->crMeasure(firstIdx);
    Segment* destination = firstMeasure ? firstMeasure->first(SegmentType::ChordRest) : nullptr;
    if (!destination) {
        error = tr("Não achei onde colar a proposta.");
        return false;
    }
    const staff_idx_t firstStaff = part->staves().front()->idx();
    const staff_idx_t lastStaff = part->staves().back()->idx();

    INotationUndoStackPtr undo = notation->undoStack();
    undo->prepareChanges(muse::TranslatableString("undoableAction", "Atelier proposal"));

    XmlReader xml(clip);
    if (!score->pasteStaff(xml, destination, firstStaff)) {
        undo->rollbackChanges();
        error = tr("A proposta não coube nos compassos escolhidos (o ritmo ou o tamanho não casam).");
        return false;
    }

    const track_idx_t firstTrack = staff2track(firstStaff);
    const track_idx_t lastTrack = staff2track(lastStaff + 1);
    int idx = firstIdx;
    for (Measure* m = firstMeasure; m && idx <= lastIdx; m = m->nextMeasure(), ++idx) {
        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            for (Note* note : notesOf(s, firstTrack, lastTrack)) {
                note->undoChangeProperty(Pid::COLOR, PropertyValue(PROPOSAL_COLOR));
            }
        }
    }

    undo->commitChanges();
    return true;
}

// ------------------------------------------------------------------ aceitar e rejeitar

void AtelierBridge::removeProposalColor(const INotationPtr& notation)
{
    Score* score = notation->elements()->msScore();
    if (!score) {
        return;
    }

    // Tira a cor direto (sem criar outra ação de desfazer): Ctrl+Z continua desfazendo a proposta inteira de uma vez.
    const track_idx_t tracks = score->nstaves() * VOICES;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (Note* note : notesOf(s, 0, tracks)) {
            if (note->color() == PROPOSAL_COLOR) {
                note->resetProperty(Pid::COLOR);
            }
        }
    }
    score->setUpdateAll();
    score->update();
    notation->notationChanged().notify();
}

void AtelierBridge::acceptProposal()
{
    if (!m_hasProposal) {
        return;
    }
    INotationPtr notation = m_proposalNotation.lock();
    forgetProposal();
    if (notation) {
        removeProposalColor(notation);
    }
}

void AtelierBridge::rejectProposal()
{
    if (!m_hasProposal) {
        return;
    }
    INotationPtr notation = m_proposalNotation.lock();
    if (!notation) {
        forgetProposal();
        return;
    }

    INotationUndoStackPtr undo = notation->undoStack();
    if (undo->currentStateIndex() != m_stateIndexAfterProposal) {
        // Aconteceu outra edição depois da proposta; ela já tinha sido aceita.
        forgetProposal();
        setExplanation(tr("A partitura foi editada depois da proposta, então não dá para rejeitá-la. Use Ctrl+Z."));
        return;
    }

    m_applying = true;
    notation->interaction()->undo();
    m_applying = false;

    forgetProposal();
    setExplanation(tr("Proposta rejeitada. A partitura voltou ao que era."));
}

void AtelierBridge::forgetProposal()
{
    m_proposalNotation.reset();
    setHasProposal(false);
}

// ------------------------------------------------------------------ edição manual aceita a proposta

void AtelierBridge::watchNotation()
{
    INotationPtr notation = globalContext()->currentNotation();
    if (notation == m_watchedNotation.lock()) {
        return;
    }
    m_watchedNotation = notation;
    if (!notation) {
        return;
    }
    notation->undoStack()->stackChanged().onNotify(this, [this]() { onUndoStackChanged(); }, Asyncable::Mode::SetReplace);
}

void AtelierBridge::onUndoStackChanged()
{
    if (m_applying || !m_hasProposal) {
        return;
    }
    INotationPtr notation = m_proposalNotation.lock();
    if (!notation) {
        forgetProposal();
        return;
    }

    const size_t current = notation->undoStack()->currentStateIndex();
    if (current == m_stateIndexAfterProposal) {
        return;
    }

    forgetProposal();
    if (current < m_stateIndexAfterProposal) {
        setExplanation(tr("A proposta foi desfeita."));
        return;
    }
    // O compositor editou a partitura: a proposta fica valendo (tira a cor).
    removeProposalColor(notation);
    setExplanation(m_explanation + tr("\n\n(A proposta foi aceita porque você editou a partitura.)"));
}

// ------------------------------------------------------------------ teste automático
// Roda o fluxo todo (enviar, aplicar em vermelho, rejeitar, aceitar, desfazer) sem ninguém clicando e escreve
// o resultado em %LOCALAPPDATA%\Atelier\logs\autotest.log. Só liga com ATELIER_AUTOTEST=1.
// ATELIER_AUTOTEST_COMMAND troca o pedido (padrão: __hello__).

void AtelierBridge::autotestLog(const QString& line)
{
    const QString dir = qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Atelier/logs");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/autotest.log"));
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        file.write((line + QStringLiteral("\n")).toUtf8());
    }
}

QString AtelierBridge::autotestSnapshot() const
{
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        return QStringLiteral("sem partitura");
    }
    Score* score = notation->elements()->msScore();
    int notes = 0;
    int colored = 0;
    qint64 pitchSum = 0;
    const track_idx_t tracks = score->nstaves() * VOICES;
    for (Segment* s = score->firstSegment(SegmentType::ChordRest); s; s = s->next1(SegmentType::ChordRest)) {
        for (Note* note : notesOf(s, 0, tracks)) {
            ++notes;
            pitchSum += note->pitch();
            colored += note->color() == PROPOSAL_COLOR ? 1 : 0;
        }
    }
    return QStringLiteral("pautas=%1 notas=%2 somaDasAlturas=%3 notasVermelhas=%4 indiceDesfazer=%5 propostaPendente=%6")
           .arg(score->parts().size()).arg(notes).arg(pitchSum).arg(colored)
           .arg(notation->undoStack()->currentStateIndex()).arg(m_hasProposal ? QStringLiteral("sim") : QStringLiteral("nao"));
}

void AtelierBridge::startAutotest()
{
    autotestLog(QStringLiteral("=== teste automatico iniciado ==="));
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        autotestLog(QStringLiteral("FALHOU: nenhuma partitura aberta"));
        return;
    }
    m_autotestStep = 0;
    m_autotestWaitTicks = 0;
    connect(&m_autotestTimer, &QTimer::timeout, this, &AtelierBridge::autotestStep, Qt::UniqueConnection);
    m_autotestTimer.start(700);
}

void AtelierBridge::autotestSelect(const INotationPtr& notation)
{
    if (!qEnvironmentVariableIsSet("ATELIER_AUTOTEST_STAFF")) {
        notation->interaction()->selectAll();
        return;
    }
    // Seleciona todos os compassos de uma só pauta (como o compositor faria com o mouse).
    Score* score = notation->elements()->msScore();
    const staff_idx_t staff = qEnvironmentVariableIntValue("ATELIER_AUTOTEST_STAFF");
    ChordRest* first = nullptr;
    ChordRest* last = nullptr;
    for (Segment* seg = score->firstSegment(SegmentType::ChordRest); seg; seg = seg->next1(SegmentType::ChordRest)) {
        EngravingItem* e = seg->element(staff2track(staff));
        if (e && e->isChordRest()) {
            first = first ? first : toChordRest(e);
            last = toChordRest(e);
        }
    }
    if (first && last) {
        notation->interaction()->select({ first }, SelectType::SINGLE, staff);
        notation->interaction()->select({ last }, SelectType::RANGE, staff);
    }
}

void AtelierBridge::autotestStep()
{
    INotationPtr notation = globalContext()->currentNotation();
    if (!notation) {
        m_autotestTimer.stop();
        return;
    }

    const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    if (mode == QLatin1String("cancel")) {
        // Envia e cancela no meio da espera (use com um cérebro lento).
        switch (m_autotestStep++) {
        case 0: autotestSelect(notation); break;
        case 1: setCommand(QStringLiteral("qualquer pedido")); sendSelection(); break;
        case 2:
            autotestLog(QStringLiteral("C1 esperando:        ") + autotestSnapshot() + QStringLiteral(" ocupado=") + (m_busy ? QStringLiteral("sim") : QStringLiteral("nao")));
            cancelRequest();
            break;
        case 3:
            autotestLog(QStringLiteral("C2 apos cancelar:    ocupado=") + (m_busy ? QStringLiteral("sim") : QStringLiteral("nao"))
                        + QStringLiteral(" painel: ") + m_explanation);
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
    if (mode == QLatin1String("empty")) {
        // Seleção vazia, e depois uma seleção só de pausas (ATELIER_AUTOTEST_STAFF = pauta vazia).
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        switch (m_autotestStep++) {
        case 0: notation->interaction()->clearSelection(); break;
        case 1: setCommand(QStringLiteral("__hello__")); sendSelection(); break;
        case 2:
            autotestLog(QStringLiteral("E1 sem selecao:      ") + m_explanation);
            autotestSelect(notation);
            break;
        case 3: sendSelection(); break;
        case 4:
            autotestLog(QStringLiteral("E2 so pausas:        ") + m_explanation + QStringLiteral(" | ") + autotestSnapshot());
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
    if (mode == QLatin1String("edit")) {
        // Com proposta pendente, uma edição manual aceita a proposta.
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        switch (m_autotestStep++) {
        case 0: autotestSelect(notation); break;
        case 1: setCommand(QStringLiteral("__hello__")); sendSelection(); break;
        case 2: {
            autotestLog(QStringLiteral("M1 pendente:         ") + autotestSnapshot());
            Score* score = notation->elements()->msScore();
            Segment* seg = score->firstSegment(SegmentType::ChordRest);
            std::vector<Note*> notes = notesOf(seg, 0, score->nstaves() * VOICES);
            if (!notes.empty()) {
                notation->undoStack()->prepareChanges(muse::TranslatableString("undoableAction", "Edição manual de teste"));
                notes.front()->undoChangeProperty(Pid::SMALL, PropertyValue(true));
                notation->undoStack()->commitChanges();
            }
        } break;
        case 3:
            autotestLog(QStringLiteral("M2 apos edicao:      ") + autotestSnapshot() + QStringLiteral(" painel: ") + m_explanation.right(80));
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    if (m_busy && ++m_autotestWaitTicks < 600) {   // espera a resposta do cérebro (até ~7 min)
        return;
    }
    m_autotestWaitTicks = 0;

    const QString command = qEnvironmentVariable("ATELIER_AUTOTEST_COMMAND", QStringLiteral("__hello__"));

    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ONLY_ADDPART")) {
        // Teste mínimo: criar uma pauta e desfazer, sem mais nada.
        QString addError;
        switch (m_autotestStep++) {
        case 0:
            autotestLog(QStringLiteral("A inicio:            ") + autotestSnapshot());
            addPart(notation, qEnvironmentVariable("ATELIER_AUTOTEST_ONLY_ADDPART"), addError);
            break;
        case 1:
            autotestLog(QStringLiteral("B apos criar pauta:  ") + autotestSnapshot() + addError);
            notation->interaction()->undo();
            break;
        case 2:
            autotestLog(QStringLiteral("C apos desfazer:     ") + autotestSnapshot());
            notation->interaction()->redo();
            break;
        case 3:
            autotestLog(QStringLiteral("D apos refazer:      ") + autotestSnapshot());
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default:
            m_autotestTimer.stop();
            break;
        }
        return;
    }

    switch (m_autotestStep++) {
    case 0:
        autotestLog(QStringLiteral("0 inicio:            ") + autotestSnapshot());
        autotestSelect(notation);
        break;
    case 1:
        setCommand(command);
        sendSelection();
        break;
    case 2:
        autotestLog(QStringLiteral("1 apos enviar:       ") + autotestSnapshot());
        autotestLog(QStringLiteral("  painel: ") + m_explanation.left(300).replace(QLatin1Char('\n'), QLatin1Char(' ')));
        rejectProposal();
        break;
    case 3:
        autotestLog(QStringLiteral("2 apos rejeitar:     ") + autotestSnapshot());
        autotestSelect(notation);   // desfazer pode ter limpado a seleção
        sendSelection();
        break;
    case 4:
        autotestLog(QStringLiteral("3 apos reenviar:     ") + autotestSnapshot());
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_PENDING")) {
            autotestLog(QStringLiteral("=== proposta deixada pendente para conferir na tela ==="));
            m_autotestTimer.stop();
            break;
        }
        acceptProposal();
        break;
    case 5:
        autotestLog(QStringLiteral("4 apos aceitar:      ") + autotestSnapshot());
        notation->interaction()->undo();
        break;
    case 6:
        autotestLog(QStringLiteral("5 apos 1 Ctrl+Z:     ") + autotestSnapshot());
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ADDPART")) {
            QString addError;
            m_applying = true;
            Part* added = addPart(notation, qEnvironmentVariable("ATELIER_AUTOTEST_ADDPART"), addError);
            m_applying = false;
            autotestLog(QStringLiteral("6 apos criar pauta:  ") + autotestSnapshot()
                        + (added ? QString() : QStringLiteral(" ERRO: ") + addError));
            notation->interaction()->undo();
        }
        break;
    case 7:
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ADDPART")) {
            autotestLog(QStringLiteral("7 apos Ctrl+Z:       ") + autotestSnapshot());
        }
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
        break;
    default:
        m_autotestTimer.stop();
        break;
    }
}
