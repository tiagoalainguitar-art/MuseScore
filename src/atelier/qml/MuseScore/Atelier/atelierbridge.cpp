/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#include "atelierbridge.h"
#include "atelierutil.h"

#include <algorithm>
#include <limits>
#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QUrl>

#include "draw/types/color.h"
#include "io/buffer.h"

#include "engraving/dom/chord.h"
#include "engraving/dom/engravingitem.h"
#include "engraving/dom/instrtemplate.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/note.h"
#include "engraving/dom/part.h"
#include "engraving/dom/score.h"
#include "engraving/dom/scoreorder.h"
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

using namespace mu::atelier::util;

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

    m_selectionTimer.setInterval(1000);
    connect(&m_selectionTimer, &QTimer::timeout, this, [this]() {
        const QString text = selectionText();
        const QVariantList parts = partList();
        if (text != m_selectionInfo || parts != m_partItems) {
            m_selectionInfo = text;
            m_partItems = parts;
            emit selectionInfoChanged();
        }
    });
    m_selectionTimer.start();

    // Ferramentas das outras abas: o relógio do "processando" e o acompanhamento das tarefas em segundo plano.
    connect(&m_toolTimer, &QTimer::timeout, this, [this]() {
        ++m_toolSeconds;
        emit toolSecondsChanged();
    });
    connect(&m_jobTimer, &QTimer::timeout, this, &AtelierBridge::pollLibraryJob);
    connect(&m_dictationTimer, &QTimer::timeout, this, &AtelierBridge::pollDictation);
    connect(&m_recorderTimer, &QTimer::timeout, this, &AtelierBridge::pollRecorder);
    connect(&m_playerTimer, &QTimer::timeout, this, &AtelierBridge::pollPlayer);
    checkRecorderOnOpen();   // um ditado que ficou gravando com o painel fechado aparece com "Parar o ditado"

    loadStoredFormation();
    // currentMasterNotationChanged() e currentProjectChanged() são a mesma notificação: uma assinatura só.
    globalContext()->currentMasterNotationChanged().onNotify(this, [this]() {
        updateWork();
        watchProject();
    });
    updateWork();
    watchProject();

    globalContext()->currentNotationChanged().onNotify(this, [this]() {
        if (m_hasProposal && m_proposalNotation.lock() != globalContext()->currentNotation()) {
            forgetProposal();   // trocou de partitura: a proposta continua lá, mas deixa de ser acompanhada
        }
        watchNotation();
    });
    watchNotation();

    // O backup automático (relógio de 10 minutos, "proposta aceita", ganchos de fechar) é do serviço AtelierBackup, que
    // vive com o programa e não com este painel. Aqui só se acompanha o que ele faz, para atualizar a aba Backups.
    backup()->backupsChanged().onNotify(this, [this]() { onBackupFinished(); });
    if (!backup()->lastFailure().isEmpty()) {   // um backup automático falhou com o painel fechado: avisa ao abrir
        m_backupsStatus = tr("O último backup não foi feito: %1").arg(backup()->lastFailure());
    }

    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST")) {
        QTimer::singleShot(12000, this, &AtelierBridge::startAutotest);
    }
}

AtelierBridge::~AtelierBridge()
{
    // Nada de resposta chegando para uma ponte que já não existe: para os pedidos e os relógios.
    m_pollTimer.stop();
    m_toolTimer.stop();
    m_selectionTimer.stop();
    m_jobTimer.stop();
    m_dictationTimer.stop();
    m_recorderTimer.stop();
    m_playerTimer.stop();
    m_autotestTimer.stop();
    for (QNetworkReply* reply : { m_proposalReply.data(), m_toolReply.data() }) {
        if (reply) {
            reply->disconnect(this);
            reply->abort();
        }
    }

    // Só para o teste automático: registra quando a ponte deixa de existir (o painel foi desmontado).
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && !QCoreApplication::closingDown()) {
        autotestLog(QStringLiteral("  [ponte destruida] com o programa ainda aberto"));
    }
}

// ------------------------------------------------------------------ conexão

QString AtelierBridge::statusText() const
{
    if (m_connected) {
        // O nome do modelo, sem o código ("claude-sonnet-5-5" vira "Sonnet").
        const QString lower = m_model.toLower();
        const QString friendly = lower.contains(QLatin1String("haiku")) ? QStringLiteral("Haiku")
                                 : lower.contains(QLatin1String("sonnet")) ? QStringLiteral("Sonnet")
                                 : lower.contains(QLatin1String("opus")) ? QStringLiteral("Opus") : QString();
        return friendly.isEmpty() ? tr("Cérebro conectado") : tr("Cérebro conectado (%1)").arg(friendly);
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
    const bool justConnected = connected && !m_connected;
    m_connected = connected;
    m_model = model;
    emit connectedChanged();

    if (justConnected) {
        // O cérebro acabou de aparecer: busca o que depende dele.
        loadInstruments();
        loadSavedFormations();
        refreshUsage();
        reloadNotebook();
        loadConfig();
        refreshIdeas();
        refreshBackups();
        refreshDictation();
        m_celularRegistered.clear();   // o cérebro pode ter sido trocado: registra a obra aberta de novo
        m_celularRegisterUnsupported = false;
        m_celularRegisterNotice.clear();
        registerCelularWork();
    }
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
    if (busy) {
        m_toolSeconds = 0;
        m_toolTimer.start(1000);   // o mesmo relógio "Processando… N s" das outras abas
    } else if (!m_toolBusy) {
        m_toolTimer.stop();
    }
    emit busyChanged();
    emit messagesChanged();   // o pedido ainda sem resposta aparece (ou some) do chat
    emit toolSecondsChanged();
    syncWorkBusy();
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
    updateWorkSaved();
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
        // O que falhou na primeira vez (cérebro ainda subindo) é tentado de novo a cada batida de saúde.
        if (m_instruments.isEmpty() && !m_instrumentsLoading) {
            loadInstruments();
        }
        if (m_monthSpend.isEmpty() && !m_usageLoading) {
            refreshUsage();
        }
        registerCelularWork();   // o título da obra pode ter mudado: só pede ao cérebro se mudou
    } else {
        setConnected(false);
    }
}

// ------------------------------------------------------------------ envio da seleção

bool AtelierBridge::exportMusicXml(const INotationPtr& notation, QString& musicXml, QString& error) const
{
    muse::io::Buffer buffer;
    buffer.open(muse::io::IODevice::WriteOnly);
    project::INotationWriterPtr writer = writers()->writer("musicxml");
    if (!writer) {
        error = tr("Não encontrei o exportador de MusicXML do MuseScore.");
        return false;
    }
    const muse::Ret ret = writer->write(notation, buffer);
    if (!ret) {
        error = tr("Não consegui exportar a partitura para MusicXML.");
        return false;
    }
    buffer.close();
    musicXml = QString::fromUtf8(buffer.data().toQByteArray());
    return true;
}

QJsonObject AtelierBridge::buildRequest(const INotationPtr& notation, QString& error) const
{
    SelectionInfo info;
    if (!readSelection(notation, false, info, error)) {
        return {};
    }
    // A obra inteira é exportada pelo exportador do próprio MuseScore; o cérebro recorta a seleção.
    const QJsonObject selection = selectionJson(notation, info, error);
    if (selection.isEmpty()) {
        return {};
    }

    QJsonObject body;
    body["command"] = m_command.trimmed();
    body["mode"] = m_mode;   // sem "funcao": o cérebro escolhe a certa para cada modo
    body["selection"] = selection;
    // A formação escolhida só vale ao orquestrar; vazia, valem as pautas que já existem.
    body["context"] = contextJson(notation, &info, m_mode == MODE_ORCHESTRATE);
    return body;
}

void AtelierBridge::sendSelection()
{
    if (m_busy) {
        return;
    }
    if (workBusy()) {   // uma ferramenta de outra aba está esperando o cérebro
        setExplanation(tr("Há outra ação em andamento. Espere terminar ou toque em Cancelar."));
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

    // As propostas aceitas antes ganham a versão final (a que a pessoa deixou na partitura) antes de este pedido
    // mexer em qualquer coisa. A pendente, aceita agora, ainda não teve tempo de ser editada: fica para depois.
    finalizeLearning();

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
    m_requestStamp = takeStamp(notation);
    m_proposalNotation = notation;
    m_pendingCommand = m_command.trimmed();
    m_helloRequest = m_pendingCommand == QLatin1String("__hello__");   // pedido de teste da ponte: não entra no aprendizado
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
    m_pendingCommand.clear();
    setBusy(false);
    refreshUsage();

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
        setExplanation(apiError(status, QJsonDocument(json)));
        return;
    }

    if (!stampMatches(m_proposalNotation.lock(), m_requestStamp)) {
        m_proposalNotation.reset();
        setExplanation(staleMessage());
        return;
    }
    presentProposal(m_proposalNotation.lock(), json);
}

//! Aplica a proposta que o cérebro devolveu (em vermelho, numa única ação de desfazer) e mostra no painel a explicação,
//! as referências e os avisos. Vale para o pedido do chat e para as ferramentas das outras abas.
bool AtelierBridge::presentProposal(const INotationPtr& currentTarget, const QJsonObject& json)
{
    INotationPtr notation = currentTarget;
    // O cérebro já guardou o pedido e a explicação no caderno da obra: só precisa reler.
    m_lastProposalId = json.value(QStringLiteral("proposal_id")).toString();
    m_lastExplanation = json.value(QStringLiteral("explanation")).toString().trimmed();
    noteNotebookWrite();
    reloadNotebook();

    if (!notation || notation != globalContext()->currentNotation()) {
        m_proposalNotation.reset();
        setExplanation(tr("Você trocou de partitura enquanto o cérebro respondia. Envie de novo."));
        return false;
    }

    QString error;
    if (!applyProposal(notation, json, error)) {
        m_proposalNotation.reset();
        setExplanation(tr("Não consegui aplicar a proposta na partitura: %1").arg(error));
        return false;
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
    return true;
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
    setApplying(true);

    // Os "pN" valem para as pautas de ANTES da proposta: guarda os ponteiros agora, porque criar pautas pode
    // deslocar os índices de score->parts() (os objetos Part continuam os mesmos).
    const std::vector<Part*> initialParts = score->parts();

    bool ok = true;
    bool createdStaff = false;
    bool replacedAlready = false;
    Part* lastAdded = nullptr;

    // Para o aprendizado: as pautas que a proposta escreveu (na ordem das operações) e os compassos.
    LearningRecord learning;
    learning.proposalId = proposal.value(QStringLiteral("proposal_id")).toString();
    learning.workId = m_helloRequest ? QString() : m_workId;
    learning.notation = notation;
    learning.firstIdx = std::numeric_limits<int>::max();
    learning.lastIdx = -1;
    for (const QJsonValue& value : operations) {
        const QJsonObject op = value.toObject();
        const QString kind = op.value(QStringLiteral("op")).toString();

        if (kind == QLatin1String("add_part")) {
            lastAdded = addPart(notation, op.value(QStringLiteral("musescore_instrument")).toString(), error,
                                op.value(QStringLiteral("staff_name")).toString().trimmed());
            if (!lastAdded) {
                ok = false;
                break;
            }
            createdStaff = true;
        } else if (kind == QLatin1String("replace_region")) {
            Part* target = lastAdded;
            const QRegularExpressionMatch match = tokenPattern.match(op.value(QStringLiteral("part")).toString());
            if (match.hasMatch()) {
                const size_t index = match.captured(1).toULongLong();
                target = index < initialParts.size() ? initialParts[index] : nullptr;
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
            replacedAlready = true;
            const quint64 partId = target->id().toUint64();
            if (std::find(learning.partIds.begin(), learning.partIds.end(), partId) == learning.partIds.end()) {
                learning.partIds.push_back(partId);
            }
            learning.firstIdx = std::min(learning.firstIdx, firstIdx);
            learning.lastIdx = std::max(learning.lastIdx, lastIdx);
        } else if (kind == QLatin1String("insert_measures")) {
            // Compassos novos para a ponte de uma transição. Roda antes dos replace_region, que já usam as posições
            // contadas depois da inserção.
            if (replacedAlready) {
                error = tr("A proposta pede compassos novos depois de já ter trocado outros compassos; a ordem das operações não vale.");
                ok = false;
                break;
            }
            if (!insertMeasures(notation, op, error)) {
                ok = false;
                break;
            }
        } else {
            error = tr("A proposta tem uma operação desconhecida (%1).").arg(kind);
            ok = false;
            break;
        }
    }

    // Pautas novas: depois de resolver todos os destinos (os "pN" valem para as posições de antes), põe tudo na
    // ordem orquestral, com os pianos embaixo. Sem pautas novas, o arranjo do compositor fica como está.
    if (ok && createdStaff) {
        ok = reorderParts(notation, error);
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

    setApplying(false);
    if (ok) {
        m_proposalNotation = notation;
        m_stateIndexAfterProposal = undo->currentStateIndex();
        learning.measureCount = static_cast<int>(score->nmeasures());
        m_pendingLearning = learning;
        setHasProposal(true);
    }
    return ok;
}

bool AtelierBridge::reorderParts(const INotationPtr& notation, QString& error)
{
    Score* score = notation->elements()->msScore();
    const ScoreOrder& orchestral = instrumentsRepository()->order(ORCHESTRAL_ORDER_ID);
    if (!orchestral.isValid()) {
        error = tr("Não achei a ordem orquestral do MuseScore.");
        return false;
    }

    // Cada pauta ganha a posição da ordem orquestral; os teclados (piano) vão para o fim. A ordenação é estável:
    // pautas do mesmo instrumento, e os pianos entre si, mantêm a ordem que já tinham.
    struct Entry {
        const Part* part;
        bool keyboard;
        int index;
    };
    std::vector<Entry> entries;
    for (const Part* part : score->parts()) {
        const muse::String instrumentId = part->instrument()->id();
        const InstrumentTemplate& instrumentTemplate = instrumentsRepository()->instrumentTemplate(instrumentId);
        const bool keyboard = instrumentTemplate.familyId() == KEYBOARDS_FAMILY_ID
                              || instrumentId == u"piano" || instrumentId == u"grand-piano";
        entries.push_back({ part, keyboard, orchestral.instrumentSortingIndex(instrumentId, part->soloist()) });
    }

    std::vector<Entry> sorted = entries;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Entry& a, const Entry& b) {
        return a.keyboard != b.keyboard ? b.keyboard : a.index < b.index;
    });

    const bool alreadySorted = std::equal(entries.begin(), entries.end(), sorted.begin(),
                                          [](const Entry& a, const Entry& b) { return a.part == b.part; });
    if (alreadySorted) {
        return true;
    }

    PartInstrumentList list;
    for (const Entry& entry : sorted) {
        PartInstrument existing;
        existing.partId = entry.part->id();
        existing.isExistingPart = true;
        existing.isSoloist = entry.part->soloist();
        list.push_back(existing);
    }
    notation->parts()->setParts(list, orchestral);

    bool applied = score->parts().size() == sorted.size();
    for (size_t i = 0; applied && i < sorted.size(); ++i) {
        applied = score->parts()[i] == sorted[i].part;
    }
    if (!applied) {
        error = tr("Não consegui pôr as pautas na ordem orquestral.");
        return false;
    }
    return true;
}

Part* AtelierBridge::addPart(const INotationPtr& notation, const QString& museScoreInstrumentId, QString& error,
                             const QString& staffName)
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
    Part* part = score->parts().back();
    if (!staffName.isEmpty()) {
        nameStaff(notation, part, staffName);
    }
    return part;
}

//! Nome da pauta dada pelo cérebro ("Flute 1-2", "Horn in F 3-4", "Violin 1"): vira o nome longo; o nome curto
//! é a abreviação do instrumento (sem a tonalidade, "Hn. in F" vira "Hn.") mais os números ("Fl. 1-2", "Hn. 3-4").
//! Sem números, só o nome longo muda.
void AtelierBridge::nameStaff(const INotationPtr& notation, Part* part, const QString& staffName)
{
    static const QRegularExpression numbersPattern(QStringLiteral("\\s(\\d+(?:\\s*[-–]\\s*\\d+)?)$"));

    InstrumentKey key;
    key.instrumentId = part->instrumentId();
    key.partId = part->id();
    key.tick = Part::MAIN_INSTRUMENT_TICK;

    INotationPartsPtr parts = notation->parts();
    static const QRegularExpression transpositionPattern(QStringLiteral("\\s+in\\s+\\S+$"));   // "Hn. in F" vira "Hn."
    QString abbreviature = part->instrument()->abbreviatureAsPlainText().toQString();
    abbreviature.remove(transpositionPattern);
    const QRegularExpressionMatch numbers = numbersPattern.match(staffName);
    parts->setInstrumentName(key, staffName);
    if (numbers.hasMatch() && !abbreviature.isEmpty()) {
        parts->setInstrumentAbbreviature(key, abbreviature + QLatin1Char(' ') + numbers.captured(1));
    }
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

//! Operação "insert_measures": cria `count` compassos vazios depois do compasso `after_index` (ou `after_measure`), na
//! fórmula `time_signature`, sem mexer na armadura, na clave e na fórmula do compasso que vinha depois. Tudo numa única
//! ação de desfazer (a mesma da proposta): Rejeitar e Ctrl+Z tiram os compassos novos junto com o resto.
bool AtelierBridge::insertMeasures(const INotationPtr& notation, const QJsonObject& op, QString& error)
{
    Score* score = notation->elements()->msScore();
    INotationUndoStackPtr undo = notation->undoStack();

    const int count = op.value(QStringLiteral("count")).toInt();
    if (count < 1 || count > MAX_INSERTED_MEASURES) {
        error = tr("A proposta pediu %1 compassos novos; o certo é de 1 a %2.").arg(count).arg(MAX_INSERTED_MEASURES);
        return false;
    }

    const QStringList signature = op.value(QStringLiteral("time_signature")).toString().split(QLatin1Char('/'));
    const int numerator = signature.size() == 2 ? signature.at(0).trimmed().toInt() : 0;
    const int denominator = signature.size() == 2 ? signature.at(1).trimmed().toInt() : 0;
    if (numerator < 1 || denominator < 1) {
        error = tr("A proposta não disse a fórmula de compasso dos compassos novos.");
        return false;
    }
    const Fraction wanted(numerator, denominator);

    int afterIdx = -1;
    if (op.value(QStringLiteral("after_index")).isDouble()) {
        afterIdx = op.value(QStringLiteral("after_index")).toInt();
    } else {
        afterIdx = indexOfNumber(musicXmlMeasureNumbers(score), op.value(QStringLiteral("after_measure")).toInt());
    }
    if (afterIdx < 0 || afterIdx >= static_cast<int>(score->nmeasures())) {
        error = tr("Não achei o compasso depois do qual entram os compassos novos.");
        return false;
    }

    // Os compassos novos entram antes do que vinha depois (nulo: no fim da obra).
    MeasureBase* before = score->crMeasure(afterIdx + 1);

    undo->prepareChanges(muse::TranslatableString("undoableAction", "Atelier proposal"));

    // moveSignaturesClef = false: o padrão (true) levaria a armadura, a fórmula e a clave do compasso seguinte para os
    // compassos novos, e a ponte nasceria com a tonalidade de B.
    Score::InsertMeasureOptions options;
    options.createEmptyMeasures = false;
    options.moveSignaturesClef = false;
    options.needDeselectAll = false;
    options.cloneBoxToAllParts = true;

    for (int i = 0; i < count; ++i) {
        if (!score->insertMeasure(ElementType::MEASURE, before, options)) {
            undo->rollbackChanges();
            error = tr("Não consegui inserir os compassos novos (talvez haja um compasso de repetição ali).");
            return false;
        }
    }

    for (int i = 0; i < count; ++i) {
        const Measure* inserted = score->crMeasure(afterIdx + 1 + i);
        if (!inserted || !inserted->timesig().identical(wanted)) {
            undo->rollbackChanges();
            error = tr("Os compassos novos não ficaram em %1/%2; a proposta foi desfeita.").arg(numerator).arg(denominator);
            return false;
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
    learningAccepted();
    emit proposalAccepted();   // antes de "sem proposta": quem escuta distingue aceitar de rejeitar
    forgetProposal();
    if (notation) {
        removeProposalColor(notation);
    }
    backup()->requestBackup(QStringLiteral("proposta aceita"));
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

    setApplying(true);
    notation->interaction()->undo();
    setApplying(false);

    forgetProposal();
    setExplanation(tr("Proposta rejeitada. A partitura voltou ao que era."));
}

void AtelierBridge::forgetProposal()
{
    m_proposalNotation.reset();
    m_pendingLearning = LearningRecord();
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

    const bool undone = current < m_stateIndexAfterProposal;
    if (!undone) {
        learningAccepted();   // o compositor editou a partitura: a proposta foi aceita
        emit proposalAccepted();
    }
    forgetProposal();
    if (undone) {
        setExplanation(tr("A proposta foi desfeita."));
        return;
    }
    // O compositor editou a partitura: a proposta fica valendo (tira a cor).
    removeProposalColor(notation);
    setExplanation(m_explanation + tr("\n\n(A proposta foi aceita porque você editou a partitura.)"));
    backup()->requestBackup(QStringLiteral("proposta aceita"));
}

// ------------------------------------------------------------------ aprendizado (sugestão × versão final)
// O cérebro guarda, para cada proposta aceita, o que a IA sugeriu e o que ficou na partitura. Tudo aqui é "dispara e
// esquece": erro nunca vira janela nem trava a edição.
//
// Região da proposta: as pautas ficam guardadas pelo identificador próprio de cada uma (não pela posição), e os "pN"
// são calculados na hora de falar com o cérebro, com a ordem da partitura de agora. Assim valem mesmo com pautas
// criadas pela proposta e com a reordenação. Os compassos ficam guardados por posição (0 = primeiro).

QJsonArray AtelierBridge::learningTokens(const INotationPtr& notation, const LearningRecord& record) const
{
    Score* score = notation->elements()->msScore();
    QJsonArray tokens;
    if (!score) {
        return tokens;
    }
    const std::vector<Part*>& parts = score->parts();
    for (const quint64 id : record.partIds) {
        const auto found = std::find_if(parts.begin(), parts.end(), [id](const Part* part) { return part->id().toUint64() == id; });
        if (found == parts.end()) {
            return QJsonArray();   // a pauta saiu da partitura (Ctrl+Z, por exemplo): não dá para exportar a região
        }
        tokens.append(QStringLiteral("p%1").arg(found - parts.begin()));
    }
    return tokens;
}

void AtelierBridge::learningNote(const QString& line)
{
    if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String("learning")) {
        autotestLog(QStringLiteral("  [aprendizado] ") + line);
    }
}

void AtelierBridge::learningAccepted()
{
    const LearningRecord record = m_pendingLearning;
    m_pendingLearning = LearningRecord();
    INotationPtr notation = record.notation.lock();
    if (record.proposalId.isEmpty() || record.workId.isEmpty() || record.lastIdx < 0 || !notation) {
        return;
    }
    const QJsonArray tokens = learningTokens(notation, record);
    if (tokens.isEmpty() || !learningRegionIsValid(notation, record)) {
        return;
    }

    m_acceptedLearning.push_back(record);
    if (m_acceptedLearning.size() > MAX_TRACKED_PROPOSALS) {
        m_acceptedLearning.erase(m_acceptedLearning.begin());
    }

    const QJsonObject region { { "tokens", tokens }, { "start_index", record.firstIdx }, { "end_index", record.lastIdx } };
    const QString proposalId = record.proposalId;
    callApi("POST", QStringLiteral("/v1/learning/accepted"),
            jsonOf({ { "work_id", record.workId }, { "proposal_id", proposalId }, { "region", region } }),
            [this, proposalId](int status, const QJsonDocument& json) {
        learningNote(QStringLiteral("aceita: status=%1 proposta=%2 %3").arg(status).arg(proposalId, status == 200 ? QString() : apiError(status, json)));
    });
}

bool AtelierBridge::learningRegionIsValid(const INotationPtr& notation, const LearningRecord& record) const
{
    // Os compassos ficam guardados por posição: se a quantidade de compassos mudou desde que a proposta foi aplicada
    // (a pessoa inseriu ou apagou compassos), a posição não aponta mais para a mesma região. Melhor não gravar do que
    // gravar uma versão final de outro trecho.
    Score* score = notation->elements()->msScore();
    return score && record.measureCount == static_cast<int>(score->nmeasures()) && record.lastIdx < record.measureCount;
}

void AtelierBridge::finalizeLearning(bool consume)
{
    if (m_acceptedLearning.empty()) {
        return;
    }
    // consume: cada proposta aceita ganha uma versão final só; sai da lista agora (volta só se o cérebro não respondeu).
    // Sem consume (painel escondido, a pessoa ainda pode estar editando) a lista fica como está: o cérebro guarda a
    // última versão final recebida, então o envio seguinte (pedido ou salvar) vale por cima deste.
    std::vector<LearningRecord> records;
    if (consume) {
        records.swap(m_acceptedLearning);
    } else {
        records = m_acceptedLearning;
    }

    INotationPtr exportedNotation;
    QString musicXml;
    std::vector<QString> discarded;   // propostas cuja região não existe mais
    for (const LearningRecord& record : records) {
        INotationPtr notation = record.notation.lock();
        Score* score = notation ? notation->elements()->msScore() : nullptr;
        if (!score) {
            discarded.push_back(record.proposalId);
            continue;
        }
        const QJsonArray tokens = learningTokens(notation, record);
        if (tokens.isEmpty() || !learningRegionIsValid(notation, record)) {
            learningNote(QStringLiteral("final descartada (a regiao nao existe mais): proposta=%1").arg(record.proposalId));
            discarded.push_back(record.proposalId);
            continue;
        }
        const std::vector<int> numbers = musicXmlMeasureNumbers(score);
        QString error;
        if (notation != exportedNotation) {
            if (!exportMusicXml(notation, musicXml, error)) {
                learningNote(QStringLiteral("final descartada (%1): proposta=%2").arg(error, record.proposalId));
                continue;
            }
            exportedNotation = notation;
        }

        const QJsonObject selection {
            { "musicxml", musicXml },
            { "start_measure", informativeMeasureNumber(numbers, record.firstIdx) },
            { "end_measure", informativeMeasureNumber(numbers, record.lastIdx) },
            { "start_index", record.firstIdx },
            { "end_index", record.lastIdx },
            { "parts", tokens },
            { "whole_score", true }
        };
        callApi("POST", QStringLiteral("/v1/learning/final"),
                jsonOf({ { "work_id", record.workId }, { "proposal_id", record.proposalId }, { "selection", selection } }),
                [this, record, consume](int status, const QJsonDocument& json) {
            learningNote(QStringLiteral("final%1: status=%2 proposta=%3 %4").arg(consume ? QString() : QStringLiteral(" provisoria"))
                         .arg(status).arg(record.proposalId, status == 200 ? QString() : apiError(status, json)));
            if (consume && status == 0) {   // o cérebro não estava ligado: tenta de novo no próximo gatilho
                m_acceptedLearning.push_back(record);
            }
        });
    }

    if (!consume && !discarded.empty()) {
        m_acceptedLearning.erase(std::remove_if(m_acceptedLearning.begin(), m_acceptedLearning.end(),
                                                [&discarded](const LearningRecord& r) {
            return std::find(discarded.begin(), discarded.end(), r.proposalId) != discarded.end();
        }), m_acceptedLearning.end());
    }
}

void AtelierBridge::flushLearning()
{
    // O painel foi escondido: pode ser só outra aba, e a pessoa ainda vai editar. Manda uma versão final provisória e
    // mantém a proposta na lista (o pedido seguinte e o salvar é que fecham). Com o programa fechando, não mexe em nada.
    if (QCoreApplication::closingDown()) {
        return;
    }
    finalizeLearning(false);
}

void AtelierBridge::watchProject()
{
    project::INotationProjectPtr old = m_watchedProject.lock();
    if (old) {
        old->saveComplited().disconnect(this);
    }
    project::INotationProjectPtr project = globalContext()->currentProject();
    m_watchedProject = project;
    if (project) {
        project->saveComplited().onReceive(this, [this](const muse::io::path_t&, project::SaveMode mode) {
            if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String("backup")) {
                autotestLog(QStringLiteral("  [obra salva, aviso do MuseScore] modo=%1 (Save=%2 SaveAs=%3 AutoSave=%4)").arg(static_cast<int>(mode))
                            .arg(static_cast<int>(project::SaveMode::Save)).arg(static_cast<int>(project::SaveMode::SaveAs))
                            .arg(static_cast<int>(project::SaveMode::AutoSave)));
            }
            // Só quando a pessoa salva: o salvamento automático não é um momento "final" da edição.
            if (mode == project::SaveMode::Save || mode == project::SaveMode::SaveAs) {
                learningNote(QStringLiteral("obra salva"));
                finalizeLearning();
            }
        });
    }
}

// ------------------------------------------------------------------ backup
// O backup automático é do serviço AtelierBackup (src/atelier/atelierbackup.{h,cpp}), criado pelo módulo: vive com o
// programa, então continua com este painel fechado. A ponte só avisa quando uma proposta é aceita, pede "fazer backup
// agora" e atualiza a lista da aba Backups quando um backup termina.

void AtelierBridge::backupNow(const QString& reason)
{
    backup()->backupNow(reason);
}

void AtelierBridge::setApplying(bool applying)
{
    m_applying = applying;
    backup()->setIgnoreChanges(applying);   // aplicar ou rejeitar uma proposta não conta como "a obra mudou" para o backup
}

void AtelierBridge::onBackupFinished()
{
    refreshBackups();
    const QString failure = backup()->lastFailure();
    if (m_backupBusy) {
        // O pedido do botão pode ter ficado na fila atrás de um backup automático: só termina quando um backup que o cobre termina.
        if (!backup()->lastFinishedReasons().contains(MANUAL_BACKUP_REASON)) {
            return;
        }
        m_backupBusy = false;
        emit backupBusyChanged();
        setBackupsStatus(failure.isEmpty() ? tr("Backup feito.") : failure);
        return;
    }
    // Backup automático: se falhou, a pessoa precisa saber (aba Backups); se deu certo, o aviso antigo some.
    if (!failure.isEmpty()) {
        setBackupsStatus(tr("O último backup não foi feito: %1").arg(failure));
    } else if (m_backupsStatus.startsWith(tr("O último backup não foi feito"))) {
        setBackupsStatus(QString());
    }
}

// ------------------------------------------------------------------ ideias, backups e pastas
// Tudo fica no cérebro (pastas em /v1/config, ideias em /v1/ideas, backups em /v1/backup). O painel só mostra a lista,
// pede as ações e traduz o "aviso" do cérebro para a faixa amarela do topo da aba.

namespace {
QString kindLabel(const QString& kind)
{
    if (kind == QLatin1String("melodia")) {
        return QObject::tr("Melodia");
    }
    if (kind == QLatin1String("orquestracao")) {
        return QObject::tr("Orquestração");
    }
    if (kind == QLatin1String("harmonia")) {
        return QObject::tr("Harmonia");
    }
    if (kind == QLatin1String("indicacao")) {
        return QObject::tr("Indicação");
    }
    return QObject::tr("Ideia");
}

QString mediaLabel(const QString& media)
{
    if (media == QLatin1String("audio")) {
        return QObject::tr("Gravação");
    }
    if (media == QLatin1String("foto")) {
        return QObject::tr("Foto");
    }
    return QObject::tr("Texto");
}

QString dayAndTime(const QString& iso)
{
    const QDateTime moment = QDateTime::fromString(iso, Qt::ISODate);
    return moment.isValid() ? moment.toString(QStringLiteral("dd/MM/yyyy HH:mm")) : iso;
}

QString sizeText(qint64 bytes)
{
    if (bytes >= 1024 * 1024) {
        return QString::number(bytes / (1024.0 * 1024.0), 'f', 1).replace(QLatin1Char('.'), QLatin1Char(',')) + QStringLiteral(" MB");
    }
    return QString::number(std::max<qint64>(1, bytes / 1024)) + QStringLiteral(" KB");
}
}

void AtelierBridge::setIdeasStatus(const QString& text)
{
    if (m_ideasStatus != text) {
        m_ideasStatus = text;
        emit ideasStatusChanged();
    }
}

void AtelierBridge::setBackupsStatus(const QString& text)
{
    if (m_backupsStatus != text) {
        m_backupsStatus = text;
        emit backupsStatusChanged();
    }
}

void AtelierBridge::loadConfig()
{
    callApi("GET", QStringLiteral("/v1/config"), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            return;
        }
        const QString ideas = json.object().value(QStringLiteral("pasta_ideias")).toString();
        const QString cloud = json.object().value(QStringLiteral("pasta_nuvem")).toString();
        const QString library = json.object().value(QStringLiteral("pasta_biblioteca")).toString();
        if (ideas != m_ideasFolder || cloud != m_cloudFolder || library != m_libraryFolder) {
            m_ideasFolder = ideas;
            m_cloudFolder = cloud;
            m_libraryFolder = library;
            emit foldersChanged();
            refreshIdeas();
        }
    });
}

void AtelierBridge::putFolder(const QString& key, const QString& path)
{
    const bool ideas = key == QLatin1String("pasta_ideias");
    QJsonObject body;
    body.insert(key, path.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(QDir::toNativeSeparators(path)));
    callApi("PUT", QStringLiteral("/v1/config"), jsonOf(body), [this, ideas](int status, const QJsonDocument& json) {
        if (status != 200) {
            if (ideas) {
                setIdeasStatus(apiError(status, json));
            } else {
                setBackupsStatus(apiError(status, json));
            }
            return;
        }
        m_ideasFolder = json.object().value(QStringLiteral("pasta_ideias")).toString();
        m_cloudFolder = json.object().value(QStringLiteral("pasta_nuvem")).toString();
        emit foldersChanged();
        if (ideas) {
            setIdeasStatus(m_ideasFolder.isEmpty() ? tr("Pasta de ideias tirada.") : tr("Pasta de ideias escolhida."));
            refreshIdeas();
        } else {
            setBackupsStatus(m_cloudFolder.isEmpty() ? tr("Pasta na nuvem tirada. Os backups ficam só neste computador.")
                                                     : tr("Pasta na nuvem escolhida. Os próximos backups também vão para ela."));
            refreshBackups();
        }
    });
}

void AtelierBridge::setCloudFolder(const QString& path)
{
    putFolder(QStringLiteral("pasta_nuvem"), path.trimmed());
}

void AtelierBridge::setIdeasFolder(const QString& path)
{
    putFolder(QStringLiteral("pasta_ideias"), path.trimmed());
}

void AtelierBridge::chooseCloudFolder()
{
    const muse::io::path_t chosen = interactive()->selectDirectory(tr("Escolha a pasta na nuvem (OneDrive ou Google Drive)").toStdString(),
                                                                   muse::io::path_t(m_cloudFolder));
    if (!chosen.empty()) {
        setCloudFolder(chosen.toQString());
    }
}

void AtelierBridge::chooseIdeasFolder()
{
    const muse::io::path_t chosen = interactive()->selectDirectory(tr("Escolha a pasta de ideias").toStdString(),
                                                                   muse::io::path_t(m_ideasFolder));
    if (!chosen.empty()) {
        setIdeasFolder(chosen.toQString());
    }
}

void AtelierBridge::refreshIdeas()
{
    const QString work = m_workId;
    const QString path = work.isEmpty() ? QStringLiteral("/v1/ideas") : QStringLiteral("/v1/ideas?work=") + encoded(work);
    callApi("GET", path, QJsonDocument(), [this, work](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            return;   // trocou de obra enquanto o cérebro respondia
        }
        QString notice;
        QVariantList list;
        if (status != 200) {
            notice = apiError(status, json);
        } else {
            notice = json.object().value(QStringLiteral("aviso")).toString();
            for (const QJsonValue& value : json.object().value(QStringLiteral("ideias")).toArray()) {
                const QJsonObject i = value.toObject();
                const QString text = i.value(QStringLiteral("text")).toString();
                list.append(QVariantMap { { "id", i.value(QStringLiteral("id")).toString() },
                                          { "kind", i.value(QStringLiteral("kind")).toString() },
                                          { "kindLabel", kindLabel(i.value(QStringLiteral("kind")).toString()) },
                                          { "media", i.value(QStringLiteral("media")).toString() },
                                          { "mediaLabel", mediaLabel(i.value(QStringLiteral("media")).toString()) },
                                          { "title", i.value(QStringLiteral("title")).toString() },
                                          { "text", text },
                                          { "file", i.value(QStringLiteral("file")).toString() },
                                          { "path", i.value(QStringLiteral("path")).toString() },
                                          { "created", dayAndTime(i.value(QStringLiteral("created")).toString()) } });
            }
        }
        if (notice != m_ideasNotice) {
            m_ideasNotice = notice;
            emit ideasNoticeChanged();
        }
        if (list != m_ideas) {
            m_ideas = list;
            emit ideasChanged();
        }
    });
}

void AtelierBridge::createIdea(const QString& text)
{
    const QString idea = text.trimmed();
    if (idea.isEmpty()) {
        setIdeasStatus(tr("Escreva a ideia antes de guardar."));
        return;
    }
    QJsonObject body { { "text", idea } };
    if (!m_workId.isEmpty()) {
        backup()->ensureWorkIdSaved();   // a ideia fica ligada ao id: ele tem de ir para o arquivo da obra
        body.insert(QStringLiteral("work_id"), m_workId);
    }
    callApi("POST", QStringLiteral("/v1/ideas"), jsonOf(body), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            setIdeasStatus(apiError(status, json));   // o texto fica na caixa: nada se perde
            return;
        }
        setIdeasStatus(tr("Ideia guardada na pasta de ideias."));
        emit ideaCreated();
        refreshIdeas();
    });
}

void AtelierBridge::archiveIdea(const QString& id)
{
    callApi("POST", QStringLiteral("/v1/ideas/") + encoded(id) + QStringLiteral("/archive"), QJsonDocument(),
            [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            setIdeasStatus(apiError(status, json));
            return;
        }
        setIdeasStatus(tr("Ideia arquivada. O arquivo continua na pasta."));
        refreshIdeas();
    });
}

void AtelierBridge::sendIdeaToChat(const QString& id)
{
    for (const QVariant& v : m_ideas) {
        const QVariantMap idea = v.toMap();
        if (idea.value(QStringLiteral("id")).toString() != id) {
            continue;
        }
        const QString text = idea.value(QStringLiteral("text")).toString().trimmed();
        if (text.isEmpty()) {
            setIdeasStatus(tr("Só ideias de texto podem ir para o chat."));
            return;
        }
        setCommand(text);
        setIdeasStatus(tr("Ideia colocada na caixa de pedido do Chat."));
        emit ideaSentToChat();
        return;
    }
}

void AtelierBridge::refreshBackups()
{
    const QString work = m_workId;
    if (work.isEmpty()) {
        if (!m_backups.isEmpty()) {
            m_backups.clear();
            emit backupsChanged();
        }
        return;
    }
    // O arquivo da obra vai junto: cópias feitas quando a obra tinha outra identidade (um id que nunca foi salvo) ainda aparecem.
    project::INotationProjectPtr project = globalContext()->currentProject();
    const QString filePath = project ? project->path().toQString() : QString();
    const QString pathPart = QFileInfo(filePath).isAbsolute() ? QStringLiteral("&path=") + encoded(QDir::toNativeSeparators(filePath)) : QString();
    callApi("GET", QStringLiteral("/v1/backup?work=") + encoded(work) + pathPart, QJsonDocument(), [this, work](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            return;
        }
        QString notice;
        QString info;
        QVariantList list;
        if (status != 200) {
            notice = apiError(status, json);
        } else {
            notice = json.object().value(QStringLiteral("mensagem")).toString();
            const auto add = [&list](const QJsonArray& copies, bool previous) {
                for (const QJsonValue& value : copies) {
                    const QJsonObject c = value.toObject();
                    list.append(QVariantMap { { "id", c.value(QStringLiteral("id")).toString() },
                                              { "title", c.value(QStringLiteral("title")).toString() },
                                              { "reason", c.value(QStringLiteral("reason")).toString() },
                                              { "created", dayAndTime(c.value(QStringLiteral("created")).toString()) },
                                              { "size", sizeText(static_cast<qint64>(c.value(QStringLiteral("size")).toDouble())) },
                                              { "file", c.value(QStringLiteral("file")).toString() },
                                              { "sourceFile", c.value(QStringLiteral("source_file")).toString() },
                                              { "previous", previous } });
                }
            };
            add(json.object().value(QStringLiteral("copias")).toArray(), false);
            const QJsonArray previous = json.object().value(QStringLiteral("anteriores")).toArray();
            add(previous, true);
            if (!previous.isEmpty()) {
                info = tr("As cópias marcadas \"sessão anterior\" são de uma vez em que esta obra tinha outra identidade (ela não foi salva depois de ganhar uma). "
                          "Restaurar funciona igual.");
            }
        }
        if (info != m_backupsInfo) {
            m_backupsInfo = info;
            emit backupsInfoChanged();
        }
        if (notice != m_backupsNotice) {
            m_backupsNotice = notice;
            emit backupsNoticeChanged();
        }
        if (list != m_backups) {
            m_backups = list;
            emit backupsChanged();
        }
    });
}

void AtelierBridge::backupFromPanel()
{
    if (m_workId.isEmpty()) {
        setBackupsStatus(tr("Abra uma partitura primeiro."));
        return;
    }
    if (m_backupBusy) {
        return;
    }
    m_backupBusy = true;
    emit backupBusyChanged();
    setBackupsStatus(tr("Fazendo o backup..."));
    backup()->backupNow(MANUAL_BACKUP_REASON);
}

//! Onde a cópia restaurada é criada: ao lado do arquivo da obra (se ele existe) ou, sem arquivo, em Documentos/Atelier.
//! É sempre um arquivo novo: a obra original nunca é sobrescrita.
QString AtelierBridge::restoreDirectory() const
{
    project::INotationProjectPtr project = globalContext()->currentProject();
    if (project && !project->path().empty() && !project->isNewlyCreated()) {
        const QFileInfo file(project->path().toQString());
        if (file.isAbsolute() && QDir(file.absolutePath()).exists()) {
            return file.absolutePath();
        }
    }
    const QString fallback = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Atelier/Restauradas");
    return QDir().mkpath(fallback) ? fallback : QString();
}

void AtelierBridge::restoreBackup(const QString& id)
{
    const QString dir = restoreDirectory();
    if (dir.isEmpty()) {
        setBackupsStatus(tr("Não achei uma pasta onde guardar a cópia restaurada."));
        return;
    }
    setBackupsStatus(tr("Restaurando..."));
    callApi("POST", QStringLiteral("/v1/backup/restore"), jsonOf({ { "id", id }, { "dest_dir", QDir::toNativeSeparators(dir) } }),
            [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            setBackupsStatus(apiError(status, json));
            return;
        }
        const QString path = QDir::fromNativeSeparators(json.object().value(QStringLiteral("path")).toString());
        const QString name = QFileInfo(path).fileName();
        m_restoredPath = path;
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String("abas")) {
            qputenv("ATELIER_AUTOTEST_MODE", "abasverify");   // a outra janela herda o ambiente: só confere a cópia e não repete o teste
        }
        // O caminho normal do MuseScore para abrir um arquivo: com uma obra aberta, ele abre numa janela nova.
        const muse::Ret ret = projectFiles()->openProject(project::ProjectFile(muse::io::path_t(path)));
        if (!ret) {
            setBackupsStatus(tr("A cópia restaurada foi criada (%1), mas não consegui abri-la. Abra-a pelo menu Arquivo.").arg(name));
            return;
        }
        setBackupsStatus(tr("Cópia restaurada aberta em outra janela: %1. A sua obra não foi mexida.").arg(name));
    });
}

// ------------------------------------------------------------------ conversa com o cérebro (caderno, formações, gasto)

void AtelierBridge::callApi(const QByteArray& verb, const QString& path, const QJsonDocument& body, ApiCallback done, int timeoutMs)
{
    QNetworkRequest request(QUrl(m_brainUrl + path));
    request.setTransferTimeout(timeoutMs);

    QNetworkReply* reply = nullptr;
    if (verb == "GET") {
        reply = m_network.get(request);
    } else if (verb == "DELETE") {
        reply = m_network.deleteResource(request);
    } else {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        const QByteArray data = body.toJson(QJsonDocument::Compact);
        reply = verb == "PUT" ? m_network.put(request, data) : m_network.post(request, data);
    }

    connect(reply, &QNetworkReply::finished, this, [reply, done]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        done(status, QJsonDocument::fromJson(reply->readAll()));
    });
}

QString AtelierBridge::apiError(int status, const QJsonDocument& json)
{
    if (status == 0) {
        return tr("Não consegui falar com o cérebro. Abra o Atelier pelo atalho que liga o cérebro.");
    }
    const QString message = json.object().value(QStringLiteral("erro")).toString();
    if (!message.isEmpty()) {
        return message;
    }
    if (status == 404 || status == 405) {
        return tr("Não encontrei esse recurso no cérebro. Ele pode ser de uma versão mais antiga: feche tudo e abra de novo pelo atalho.");
    }
    // O FastAPI devolve "detail" quando o pedido nem chega a ser entendido (texto ou lista de problemas).
    const QJsonValue detail = json.object().value(QStringLiteral("detail"));
    if (detail.isString() && !detail.toString().isEmpty()) {
        return detail.toString();
    }
    if (detail.isArray()) {
        return tr("O pedido não está no formato que o cérebro espera (%1). Feche tudo e abra de novo pelo atalho.").arg(status);
    }
    return tr("O cérebro respondeu com erro (%1).").arg(status);
}

// ------------------------------------------------------------------ obra e caderno

void AtelierBridge::updateWork()
{
    // A identidade da obra mora dentro do arquivo (etiqueta da partitura): sobrevive a renomear e mover.
    // Quem cria o id, se a obra ainda não tem, é o serviço de backup (que vive com o programa).
    const QString id = backup()->ensureWorkId();

    updateWorkSaved();
    if (id == m_workId) {
        return;
    }

    m_workId = id;
    emit celularChanged();   // "a obra aberta aparece no celular" depende da obra
    m_messages.clear();
    m_decisions.clear();
    setNotebookNotice(QString());
    emit workIdChanged();
    emit messagesChanged();
    emit decisionsChanged();
    reloadNotebook();
    refreshIdeas();
    refreshBackups();
    registerCelularWork();
}

void AtelierBridge::updateWorkSaved()
{
    // Obra que ainda não tem arquivo (nova ou importada): o caderno funciona, mas só vale se ela for salva.
    project::INotationProjectPtr project = globalContext()->currentProject();
    const bool saved = !project || (!project->path().empty() && !project->isNewlyCreated());
    if (saved != m_workSaved) {
        m_workSaved = saved;
        emit workSavedChanged();
    }

    // Cópia restaurada ("Título (restaurada 2026-11-27 23h39).mscz"): tem o mesmo atelierId da obra original.
    static const QRegularExpression restoredName(QStringLiteral("\\(restaurada \\d{4}-\\d{2}-\\d{2} \\d{2}h\\d{2}( \\(\\d+\\))?\\)\\.mscz$"));
    const bool restored = project && !project->path().empty() && restoredName.match(project->path().toQString()).hasMatch();
    const QString note = restored ? tr("Cópia restaurada: divide o caderno e os backups com a obra original.") : QString();
    if (note != m_restoredNote) {
        m_restoredNote = note;
        emit restoredNoteChanged();
    }
}

void AtelierBridge::setNotebookNotice(const QString& text)
{
    if (m_notebookNotice == text) {
        return;
    }
    m_notebookNotice = text;
    emit notebookNoticeChanged();
}

void AtelierBridge::noteNotebookWrite()
{
    // Se o id só existe na memória, a obra passa a "modificada" para o MuseScore oferecer salvar (é o arquivo que guarda o id).
    backup()->ensureWorkIdSaved();
}

QVariantList AtelierBridge::messages() const
{
    QVariantList list = m_messages;
    if (m_busy && !m_pendingCommand.isEmpty()) {
        list.append(QVariantMap { { "role", "tiago" }, { "text", m_pendingCommand }, { "pending", true } });
    }
    return list;
}

void AtelierBridge::reloadNotebook()
{
    if (m_workId.isEmpty()) {
        return;
    }
    const QString work = m_workId;
    callApi("GET", QStringLiteral("/v1/notebook?work=") + encoded(work), QJsonDocument(), [this, work](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            return;   // trocou de obra enquanto o cérebro respondia
        }
        if (status != 200) {
            if (status != 0) {
                setNotebookNotice(apiError(status, json));
            }
            return;
        }
        setNotebookNotice(QString());

        const QJsonObject notebook = json.object();
        const QString profile = notebook.value(QStringLiteral("profile")).toString();
        if (profile != m_profile) {
            m_profile = profile;
            emit profileChanged();
        }
        claimNewBigbandScore();   // a partitura nova de big band que o Atelier acabou de criar e abrir
        m_messages.clear();
        bool lastFound = m_lastProposalId.isEmpty();
        for (const QJsonValue& value : notebook.value(QStringLiteral("messages")).toArray()) {
            const QJsonObject m = value.toObject();
            const QString proposalId = m.value(QStringLiteral("proposal_id")).toString();
            lastFound = lastFound || proposalId == m_lastProposalId;
            m_messages.append(QVariantMap { { "id", m.value(QStringLiteral("id")).toString() },
                                            { "role", m.value(QStringLiteral("role")).toString() },
                                            { "text", m.value(QStringLiteral("text")).toString() },
                                            { "created", m.value(QStringLiteral("created")).toString() },
                                            { "proposal_id", proposalId } });
        }
        m_decisions.clear();
        for (const QJsonValue& value : notebook.value(QStringLiteral("decisions")).toArray()) {
            const QJsonObject d = value.toObject();
            m_decisions.append(QVariantMap { { "id", d.value(QStringLiteral("id")).toString() },
                                             { "text", d.value(QStringLiteral("text")).toString() },
                                             { "created", d.value(QStringLiteral("created")).toString() } });
        }
        emit messagesChanged();
        emit decisionsChanged();

        // A explicação da IA já está no histórico do chat: o painel de avisos fica só com o resto.
        if (!m_lastProposalId.isEmpty() && lastFound && !m_lastExplanation.isEmpty() && m_explanation.startsWith(m_lastExplanation)) {
            const QString rest = m_explanation.mid(m_lastExplanation.size()).trimmed();
            setExplanation(rest.isEmpty() ? tr("Proposta aplicada em vermelho.") : tr("Proposta aplicada em vermelho.\n\n") + rest);
        }
        m_lastProposalId.clear();
    });
}

void AtelierBridge::loadWork()
{
    updateWork();
    reloadNotebook();
}

void AtelierBridge::addDecision(const QString& text)
{
    const QString decision = text.trimmed();
    if (m_workId.isEmpty()) {
        setNotebookNotice(tr("Abra uma partitura primeiro."));
        return;
    }
    if (decision.isEmpty()) {
        setNotebookNotice(tr("Escreva a decisão antes de adicionar."));
        return;
    }
    const QString work = m_workId;
    callApi("POST", QStringLiteral("/v1/notebook/decisions"), jsonOf({ { "work", work }, { "text", decision } }),
            [this, work](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            return;
        }
        if (status != 200) {
            setNotebookNotice(apiError(status, json));
            return;
        }
        noteNotebookWrite();
        reloadNotebook();
        emit decisionAdded();
    });
}

void AtelierBridge::removeDecision(const QString& id)
{
    if (m_workId.isEmpty() || id.isEmpty()) {
        return;
    }
    const QString work = m_workId;
    callApi("DELETE", QStringLiteral("/v1/notebook/decisions/") + encoded(id) + QStringLiteral("?work=") + encoded(work), QJsonDocument(),
            [this, work](int status, const QJsonDocument& json) {
        if (work != m_workId) {
            return;
        }
        if (status != 200) {
            setNotebookNotice(apiError(status, json));
            return;
        }
        reloadNotebook();
    });
}

// ------------------------------------------------------------------ modo, instrumentos, formação e gasto

void AtelierBridge::setMode(const QString& mode)
{
    if ((mode != MODE_ORCHESTRATE && mode != MODE_EDIT) || m_mode == mode) {
        return;
    }
    m_mode = mode;
    emit modeChanged();
}

void AtelierBridge::refreshUsage()
{
    m_usageLoading = true;
    callApi("GET", QStringLiteral("/v1/usage"), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_usageLoading = false;
        if (status != 200) {
            return;
        }
        const QString spend = QString::number(json.object().value(QStringLiteral("month_usd")).toDouble(), 'f', 2).replace(QLatin1Char('.'), QLatin1Char(','));
        if (spend != m_monthSpend) {
            m_monthSpend = spend;
            emit monthSpendChanged();
        }
    });
}

void AtelierBridge::loadInstruments()
{
    m_instrumentsLoading = true;
    callApi("GET", QStringLiteral("/v1/instruments"), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        m_instrumentsLoading = false;
        if (status != 200) {
            return;
        }

        struct Family {
            const char* id;
            QString name;
        };
        const std::vector<Family> families = {
            { "cordas", tr("Cordas") }, { "madeiras", tr("Madeiras") }, { "metais", tr("Metais") },
            { "percussao", tr("Percussão") }, { "teclas", tr("Teclas") }, { "harpa", tr("Harpa") },
        };
        const auto familyIndex = [&families](const QString& id) {
            for (size_t i = 0; i < families.size(); ++i) {
                if (id == QLatin1String(families[i].id)) {
                    return static_cast<int>(i);
                }
            }
            return static_cast<int>(families.size());
        };

        std::vector<QJsonObject> items;
        for (const QJsonValue& value : json.array()) {
            items.push_back(value.toObject());
        }
        std::stable_sort(items.begin(), items.end(), [&familyIndex](const QJsonObject& a, const QJsonObject& b) {
            return familyIndex(a.value(QStringLiteral("family")).toString()) < familyIndex(b.value(QStringLiteral("family")).toString());
        });

        m_instruments.clear();
        QString previousFamily;
        for (const QJsonObject& item : items) {
            const QString family = item.value(QStringLiteral("family")).toString();
            const int index = familyIndex(family);
            m_instruments.append(QVariantMap { { "id", item.value(QStringLiteral("id")).toString() },
                                               { "name", item.value(QStringLiteral("name_pt")).toString() },
                                               { "family", family },
                                               { "familyName", index < static_cast<int>(families.size()) ? families[index].name : family },
                                               { "defaultPerStaff", item.value(QStringLiteral("default_per_staff")).toInt() == 2 ? 2 : 1 },
                                               { "firstOfFamily", family != previousFamily } });
            previousFamily = family;
        }

        // Esquece instrumentos guardados que o cérebro não conhece mais. A bateria fica: ela não está na lista da orquestra,
        // mas o cérebro a aceita na formação (a formação pronta de big band).
        for (auto it = m_counts.begin(); it != m_counts.end();) {
            const QString id = it.key();
            const bool known = id == QLatin1String(DRUM_SET_ID) || std::any_of(m_instruments.begin(), m_instruments.end(),
                                           [&id](const QVariant& v) { return v.toMap().value("id").toString() == id; });
            it = known ? std::next(it) : m_counts.erase(it);
        }
        for (auto it = m_perStaff.begin(); it != m_perStaff.end();) {
            it = m_counts.contains(it.key()) ? std::next(it) : m_perStaff.erase(it);
        }
        emit instrumentsChanged();
        emit formationChanged();
    });
}

QString AtelierBridge::instrumentName(const QString& id) const
{
    for (const QVariant& v : m_instruments) {
        const QVariantMap map = v.toMap();
        if (map.value("id").toString() == id) {
            return map.value("name").toString();
        }
    }
    return id == QLatin1String(DRUM_SET_ID) ? tr("Bateria") : id;
}

int AtelierBridge::defaultPerStaff(const QString& id) const
{
    for (const QVariant& v : m_instruments) {
        const QVariantMap map = v.toMap();
        if (map.value("id").toString() == id) {
            return map.value("defaultPerStaff").toInt();
        }
    }
    return 0;
}

//! Quantos instrumentistas por pauta: só os instrumentos que dividem pauta por padrão (2) aceitam escolher;
//! os outros ficam em 1. Lista de instrumentos ainda sem chegar: vale só o que foi escolhido (0 = não mandar).
int AtelierBridge::formationPerStaff(const QString& instrumentId) const
{
    const int chosen = m_perStaff.value(instrumentId);
    const int standard = defaultPerStaff(instrumentId);
    if (standard == 0) {
        return chosen;
    }
    return standard == 2 && chosen > 0 ? chosen : standard;
}

QVariantList AtelierBridge::formation() const
{
    QVariantList list;
    QStringList seen;
    const auto add = [&](const QString& id) {
        const int count = m_counts.value(id);
        if (count > 0 && !seen.contains(id)) {
            seen.append(id);
            list.append(QVariantMap { { "instrument", id }, { "count", count }, { "name", instrumentName(id) },
                                      { "per_staff", formationPerStaff(id) } });
        }
    };
    for (const QVariant& v : m_instruments) {
        add(v.toMap().value("id").toString());
    }
    for (auto it = m_counts.cbegin(); it != m_counts.cend(); ++it) {
        add(it.key());
    }
    return list;
}

void AtelierBridge::setFormation(const QVariantList& items)
{
    m_counts.clear();
    m_perStaff.clear();
    for (const QVariant& v : items) {
        const QVariantMap map = v.toMap();
        const QString id = map.value("instrument").toString();
        const int count = std::clamp(map.value("count").toInt(), 0, MAX_INSTRUMENT_COUNT);
        if (!id.isEmpty() && count > 0) {
            m_counts[id] = count;
            const int perStaff = map.value("per_staff").toInt();
            if (perStaff == 1 || perStaff == 2) {
                m_perStaff[id] = perStaff;
            }
        }
    }
    storeFormation();
    emit formationChanged();
}

QString AtelierBridge::formationSummary() const
{
    const QVariantList chosen = formation();
    if (chosen.isEmpty()) {
        return tr("Formação: nenhuma — usa as pautas que já existem");
    }
    QStringList parts;
    for (const QVariant& v : chosen) {
        const QVariantMap map = v.toMap();
        QString text = QStringLiteral("%1 × %2").arg(map.value("count").toInt()).arg(map.value("name").toString());
        if (map.value("per_staff").toInt() == 2) {
            text += tr(" (2 por pauta)");
        }
        parts.append(text);
    }
    return tr("Formação: %1").arg(parts.join(QStringLiteral(", ")));
}

int AtelierBridge::formationCount(const QString& instrumentId) const
{
    return m_counts.value(instrumentId);
}

void AtelierBridge::adjustFormation(const QString& instrumentId, int delta)
{
    const int count = std::clamp(m_counts.value(instrumentId) + delta, 0, MAX_INSTRUMENT_COUNT);
    if (count == m_counts.value(instrumentId)) {
        return;
    }
    if (count == 0) {
        m_counts.remove(instrumentId);
        m_perStaff.remove(instrumentId);
    } else {
        m_counts[instrumentId] = count;
    }
    storeFormation();
    emit formationChanged();
}

void AtelierBridge::setPerStaff(const QString& instrumentId, int perStaff)
{
    // Só instrumentos escolhidos e que dividem pauta por padrão; 1 ou 2 instrumentistas por pauta.
    if ((perStaff != 1 && perStaff != 2) || !m_counts.contains(instrumentId) || defaultPerStaff(instrumentId) != 2
        || formationPerStaff(instrumentId) == perStaff) {
        return;
    }
    m_perStaff[instrumentId] = perStaff;
    storeFormation();
    emit formationChanged();
}

void AtelierBridge::clearFormation()
{
    m_counts.clear();
    m_perStaff.clear();
    storeFormation();
    emit formationChanged();
}

void AtelierBridge::loadStoredFormation()
{
    // A última formação escolhida volta quando o programa é aberto de novo.
    QSettings settings;
    const QJsonArray stored = QJsonDocument::fromJson(settings.value(SETTINGS_FORMATION).toString().toUtf8()).array();
    for (const QJsonValue& value : stored) {
        const QJsonObject item = value.toObject();
        const QString id = item.value(QStringLiteral("instrument")).toString();
        const int count = std::clamp(item.value(QStringLiteral("count")).toInt(), 0, MAX_INSTRUMENT_COUNT);
        if (!id.isEmpty() && count > 0) {
            m_counts[id] = count;
            const int perStaff = item.value(QStringLiteral("per_staff")).toInt();
            if (perStaff == 1 || perStaff == 2) {
                m_perStaff[id] = perStaff;
            }
        }
    }
}

void AtelierBridge::storeFormation() const
{
    QJsonArray array;
    for (auto it = m_counts.cbegin(); it != m_counts.cend(); ++it) {
        QJsonObject item { { "instrument", it.key() }, { "count", it.value() } };
        if (m_perStaff.contains(it.key())) {
            item["per_staff"] = m_perStaff.value(it.key());
        }
        array.append(item);
    }
    QSettings settings;
    settings.setValue(SETTINGS_FORMATION, QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact)));
}

void AtelierBridge::setFormationNotice(const QString& text)
{
    if (m_formationNotice == text) {
        return;
    }
    m_formationNotice = text;
    emit formationNoticeChanged();
}

void AtelierBridge::loadSavedFormations()
{
    callApi("GET", QStringLiteral("/v1/formations"), QJsonDocument(), [this](int status, const QJsonDocument& json) {
        if (status != 200) {
            if (status != 0) {
                setFormationNotice(apiError(status, json));
            }
            return;
        }
        m_savedFormations.clear();
        const QJsonObject all = json.object();
        for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
            QVariantList items;
            for (const QJsonValue& value : it.value().toArray()) {
                const QJsonObject item = value.toObject();
                items.append(QVariantMap { { "instrument", item.value(QStringLiteral("instrument")).toString() },
                                           { "count", item.value(QStringLiteral("count")).toInt() },
                                           { "per_staff", item.value(QStringLiteral("per_staff")).toInt() } });
            }
            m_savedFormations.append(QVariantMap { { "name", it.key() }, { "items", items } });
        }
        emit savedFormationsChanged();
    });
}

void AtelierBridge::loadSavedFormation(const QString& name)
{
    for (const QVariant& v : m_savedFormations) {
        const QVariantMap map = v.toMap();
        if (map.value("name").toString() == name) {
            setFormation(map.value("items").toList());
            setFormationNotice(tr("Formação “%1” carregada.").arg(name));
            return;
        }
    }
}

void AtelierBridge::saveFormation(const QString& name)
{
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) {
        setFormationNotice(tr("Escreva um nome para a formação."));
        return;
    }
    if (trimmed.contains(QLatin1Char('/')) || trimmed.contains(QLatin1Char('\\'))) {
        setFormationNotice(tr("O nome da formação não pode ter barra (/)."));
        return;
    }
    const QVariantList chosen = formation();
    if (chosen.isEmpty()) {
        setFormationNotice(tr("Escolha pelo menos um instrumento antes de salvar."));
        return;
    }
    QJsonArray items;
    for (const QVariant& v : chosen) {
        const QVariantMap map = v.toMap();
        QJsonObject item { { "instrument", map.value("instrument").toString() }, { "count", map.value("count").toInt() } };
        if (map.value("per_staff").toInt() > 0) {
            item["per_staff"] = map.value("per_staff").toInt();
        }
        items.append(item);
    }
    callApi("PUT", QStringLiteral("/v1/formations/") + encoded(trimmed), QJsonDocument(items), [this, trimmed](int status, const QJsonDocument& json) {
        if (status != 200) {
            setFormationNotice(apiError(status, json));
            return;
        }
        setFormationNotice(tr("Formação “%1” salva.").arg(trimmed));
        loadSavedFormations();
    });
}

void AtelierBridge::deleteFormation(const QString& name)
{
    if (name.isEmpty()) {
        return;
    }
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))) {
        setFormationNotice(tr("O nome da formação não pode ter barra (/)."));
        return;
    }
    callApi("DELETE", QStringLiteral("/v1/formations/") + encoded(name), QJsonDocument(), [this, name](int status, const QJsonDocument& json) {
        if (status != 200) {
            setFormationNotice(apiError(status, json));
            return;
        }
        setFormationNotice(tr("Formação “%1” apagada.").arg(name));
        loadSavedFormations();
    });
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

//! Modos "chat" e "chatverify" (obra, caderno e identidade da obra).
//! chat: mostra o id da obra, envia __hello__, confere o caderno, anota uma decisão e salva a obra em
//! ATELIER_AUTOTEST_SAVE (.mscz). A parte de renomear e reabrir é feita de fora: o script abre o arquivo
//! renomeado com o modo chatverify, que só mostra o id e o caderno que encontrou.
void AtelierBridge::autotestChatStep(const INotationPtr& notation)
{
    const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    const auto yesNo = [](bool value) { return value ? QStringLiteral("sim") : QStringLiteral("nao"); };
    const auto decisionTexts = [this]() {
        QStringList texts;
        for (const QVariant& v : m_decisions) {
            texts.append(v.toMap().value("text").toString());
        }
        return texts.join(QStringLiteral(" | "));
    };
    const auto finish = [this]() {
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
    };
    // Espera (até ~14 s) por uma resposta assíncrona do cérebro.
    const auto waitFor = [this](bool done) {
        if (!done && ++m_autotestWaitTicks < 20) {
            --m_autotestStep;
            return true;
        }
        m_autotestWaitTicks = 0;
        return false;
    };

    if (mode == QLatin1String("chatverify")) {
        switch (m_autotestStep++) {
        case 0:
            if (waitFor(!m_decisions.isEmpty())) {
                return;
            }
            autotestLog(QStringLiteral("V1 obra reaberta:    workId=") + m_workId + QStringLiteral(" salva=") + yesNo(m_workSaved)
                        + QStringLiteral(" decisoes=") + QString::number(m_decisions.size()) + QStringLiteral(" [") + decisionTexts() + QStringLiteral("]")
                        + QStringLiteral(" mensagens=") + QString::number(m_messages.size()));
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    if (m_busy && ++m_autotestWaitTicks < 600) {
        return;
    }
    m_autotestWaitTicks = 0;

    switch (m_autotestStep++) {
    case 0:
        autotestLog(QStringLiteral("W1 obra aberta:      workId=") + m_workId + QStringLiteral(" naoVazio=") + yesNo(!m_workId.isEmpty())
                    + QStringLiteral(" salva=") + yesNo(m_workSaved) + QStringLiteral(" modo=") + m_mode);
        autotestSelect(notation);
        break;
    case 1:
        setCommand(QStringLiteral("__hello__"));
        sendSelection();
        break;
    case 2: {
        autotestLog(QStringLiteral("W2 apos enviar:      ") + autotestSnapshot() + QStringLiteral(" proposalId=") + m_lastProposalId);
        // O pedido de teste __hello__ o cérebro não grava no caderno; grava aqui o par de mensagens que
        // um pedido de verdade deixa, para conferir que o painel relê o caderno.
        const QString work = m_workId;
        const QString proposalId = m_lastProposalId;
        callApi("POST", QStringLiteral("/v1/notebook/messages"),
                jsonOf({ { "work", work }, { "role", "tiago" }, { "text", "__hello__" } }),
                [this, work, proposalId](int, const QJsonDocument&) {
            callApi("POST", QStringLiteral("/v1/notebook/messages"),
                    jsonOf({ { "work", work }, { "role", "atelier" }, { "text", "Proposta de teste." }, { "proposal_id", proposalId } }),
                    [this](int, const QJsonDocument&) { reloadNotebook(); });
        });
    } break;
    case 3:
        if (waitFor(m_messages.size() >= 2)) {
            return;
        }
        autotestLog(QStringLiteral("W3 caderno relido:   mensagens=") + QString::number(m_messages.size()) + QStringLiteral(" ultima=")
                    + (m_messages.isEmpty() ? QString() : m_messages.last().toMap().value("text").toString()));
        rejectProposal();   // a obra salva não pode levar a proposta de teste junto
        break;
    case 4:
        addDecision(QStringLiteral("tema principal = trompas"));
        break;
    case 5:
        if (waitFor(!m_decisions.isEmpty())) {
            return;
        }
        autotestLog(QStringLiteral("W4 decisao anotada:  decisoes=") + QString::number(m_decisions.size()) + QStringLiteral(" [") + decisionTexts() + QStringLiteral("]"));
        break;
    case 6: {
        const QString savePath = qEnvironmentVariable("ATELIER_AUTOTEST_SAVE");
        project::INotationProjectPtr project = globalContext()->currentProject();
        if (savePath.isEmpty() || !project) {
            autotestLog(QStringLiteral("W5 salvar:           PULADO (sem ATELIER_AUTOTEST_SAVE)"));
            break;
        }
        const muse::Ret ret = project->save(muse::io::path_t(savePath), project::SaveMode::SaveAs, false);
        updateWorkSaved();
        autotestLog(QStringLiteral("W5 obra salva:       ") + savePath + QStringLiteral(" ok=") + yesNo(ret.success()) + (ret ? QString() : QStringLiteral(" erro=") + QString::fromStdString(ret.toString()))
                    + QStringLiteral(" workId=") + m_workId + QStringLiteral(" salva=") + yesNo(m_workSaved));
    } break;
    case 7:
        finish();
        break;
    default:
        m_autotestTimer.stop();
        break;
    }
}

//! Modo "backup" (use com um cérebro de mentira, porta própria e ATELIER_DADOS de teste; ver fork/LEIA-ME.md).
//! Aceita uma proposta e confere o backup: a obra continua "modificada" (o backup não salva o arquivo do compositor),
//! com o mesmo caminho e a mesma pilha de desfazer. Depois confere que, sem mudança, o relógio não faz outro backup e,
//! com uma edição, faz (use ATELIER_BACKUP_INTERVAL_MS=3000 para não esperar 10 minutos).
//! O modo "backupverify" só abre uma cópia e registra o que encontrou (o .mscz do backup abre no MuseScore).
void AtelierBridge::autotestBackupStep(const INotationPtr& notation)
{
    const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    const auto yesNo = [](bool value) { return value ? QStringLiteral("sim") : QStringLiteral("nao"); };
    const auto finish = [this]() {
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
    };
    // Espera (até `maxTicks` voltas do relógio de 0,7 s) por uma condição assíncrona.
    static int waited = 0;
    const auto waitFor = [this](bool done, int maxTicks) {
        if (!done && ++waited < maxTicks) {
            --m_autotestStep;
            return true;
        }
        waited = 0;
        return false;
    };
    project::INotationProjectPtr project = globalContext()->currentProject();
    const auto state = [&]() {
        return QStringLiteral("modificada=") + yesNo(project && project->needSave().val)
               + QStringLiteral(" caminho=") + (project ? project->path().toQString() : QString())
               + QStringLiteral(" nova=") + yesNo(project && project->isNewlyCreated())
               + QStringLiteral(" painelVisivel=") + yesNo(parent() && parent()->property("visible").toBool())
               + QStringLiteral(" indiceDesfazer=") + QString::number(notation->undoStack()->currentStateIndex());
    };
    const auto listBackups = [this](const QString& label) {
        callApi("GET", QStringLiteral("/v1/backup?work=") + encoded(m_workId), QJsonDocument(), [this, label](int status, const QJsonDocument& json) {
            const QJsonArray copies = json.object().value(QStringLiteral("copias")).toArray();
            QStringList reasons;
            for (const QJsonValue& c : copies) {
                reasons.append(c.toObject().value(QStringLiteral("reason")).toString());
            }
            autotestLog(label + QStringLiteral("status=") + QString::number(status) + QStringLiteral(" copias=") + QString::number(copies.size())
                        + QStringLiteral(" motivos=[") + reasons.join(QStringLiteral(", ")) + QStringLiteral("] aviso=")
                        + json.object().value(QStringLiteral("aviso")).toString());
        });
    };
    static QString stateBefore;
    static int backupsBaseline = 0;

    if (mode == QLatin1String("backupverify")) {
        autotestLog(QStringLiteral("V1 backup aberto:    workId=") + m_workId + QStringLiteral(" ") + autotestSnapshot());
        finish();
        return;
    }

    if (m_busy && ++m_autotestWaitTicks < 600) {
        return;
    }
    m_autotestWaitTicks = 0;

    switch (m_autotestStep++) {
    case 0: {
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_HIDEPANEL")) {
            // Esconde o painel do Atelier (View > Atelier): a ponte, o relógio e o gancho de fechar têm de continuar vivos.
            autotestLog(QStringLiteral("B0 painel antes: visivel=") + yesNo(parent() && parent()->property("visible").toBool()));
            backup()->autotestWithoutPanel();   // o serviço assume o roteiro: a ponte some junto com o painel
            dispatcher()->dispatch("toggle-atelier-panel");
        }
        // Título com acento, barra e aspas: o nome do arquivo do backup tem de ser válido no Windows.
        if (MasterScore* masterScore = globalContext()->currentMasterNotation() ? globalContext()->currentMasterNotation()->masterScore() : nullptr) {
            masterScore->setMetaTag(u"workTitle", u"Sinfonia nº 1 / Ária: \"teste\"");
        }
        const QString savePath = qEnvironmentVariable("ATELIER_AUTOTEST_SAVE");
        if (!savePath.isEmpty() && project) {   // uma obra com arquivo (importada de MusicXML ainda não tem)
            const muse::Ret ret = project->save(muse::io::path_t(savePath), project::SaveMode::SaveAs, false);
            updateWorkSaved();
            autotestLog(QStringLiteral("B0 obra salva:       ") + savePath + QStringLiteral(" ok=") + yesNo(ret.success()));
        }
        autotestLog(QStringLiteral("B0 inicio:           workId=") + m_workId + QStringLiteral(" ") + state() + QStringLiteral(" ") + autotestSnapshot());
        setMode(MODE_EDIT);
        autotestSelect(notation);
    } break;
    case 1: setCommand(QStringLiteral("backup")); sendSelection(); break;
    case 2:
        autotestLog(QStringLiteral("B1 proposta aplicada: ") + state() + QStringLiteral(" ") + autotestSnapshot());
        stateBefore = state();
        backupsBaseline = backup()->backupsDone();
        acceptProposal();   // dispara o backup "proposta aceita"
        stateBefore = state();   // o aceitar tira a cor e não mexe na pilha de desfazer: este é o estado a comparar
        break;
    case 3:
        if (waitFor(backup()->backupsDone() > backupsBaseline && !backup()->backupRunning(), 20)) {
            return;
        }
        autotestLog(QStringLiteral("B2 apos aceitar:     ") + state() + QStringLiteral(" backupsFeitos=") + QString::number(backup()->backupsDone() - backupsBaseline));
        autotestLog(QStringLiteral("  estado igual ao de antes do backup: ") + yesNo(state() == stateBefore) + QStringLiteral(" (antes: ") + stateBefore + QStringLiteral(")"));
        listBackups(QStringLiteral("  lista: "));
        break;
    case 4:
        if (waitFor(false, 6)) {   // deixa o relógio assentar (uma volta pode ainda levar alterações de cor)
            return;
        }
        backupsBaseline = backup()->backupsDone();
        break;
    case 5:
        if (waitFor(false, 9)) {   // ~6 s sem mexer na obra: o relógio de 3 s não pode fazer outro backup
            return;
        }
        autotestLog(QStringLiteral("B3 sem mudanca:      backups novos=") + QString::number(backup()->backupsDone() - backupsBaseline) + QStringLiteral(" (esperado 0)") );
        {
            Score* score = notation->elements()->msScore();
            std::vector<Note*> notes = notesOf(score->firstSegment(SegmentType::ChordRest), 0, score->nstaves() * VOICES);
            if (!notes.empty()) {
                notation->interaction()->select({ notes.front() });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);   // uma edição de verdade
            }
        }
        break;
    case 6:
        if (waitFor(backup()->backupsDone() > backupsBaseline && !backup()->backupRunning(), 20)) {
            return;
        }
        autotestLog(QStringLiteral("B4 apos editar:      backups novos=") + QString::number(backup()->backupsDone() - backupsBaseline) + QStringLiteral(" (esperado 1) ") + state());
        listBackups(QStringLiteral("  lista: "));
        break;
    case 7:
        if (waitFor(false, 3)) {
            return;
        }
        finish();
        break;
    default: m_autotestTimer.stop(); break;
    }
}

//! Modo "abas" (use com um cérebro de mentira, porta própria e ATELIER_DADOS de teste; ver fork/LEIA-ME.md).
//! Faz o que o compositor faz nas abas Ideias e Backups: escolhe as pastas (ATELIER_AUTOTEST_IDEIAS, e opcionalmente
//! ATELIER_AUTOTEST_NUVEM), lista as ideias da pasta, cria uma ideia de texto, manda-a ao chat, arquiva, faz um backup,
//! edita a obra e restaura o backup. A cópia restaurada abre em outra janela (o caminho normal do MuseScore); essa janela
//! herda o ambiente e roda o modo "abasverify", que só registra o id da obra e o resumo das notas.
//! Quem roda compara o resumo do passo A5 (obra no momento do backup) com o V1 (cópia restaurada), confere que o arquivo
//! da obra não mudou (A7) e olha o que o cérebro guardou.
void AtelierBridge::autotestAbasStep(const INotationPtr& notation)
{
    // O modo fica guardado na primeira volta: o passo "restaurar" troca a variável para a outra janela herdar "abasverify".
    static const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    const auto yesNo = [](bool value) { return value ? QStringLiteral("sim") : QStringLiteral("nao"); };
    const auto finish = [this]() {
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
            QCoreApplication::quit();
        }
    };
    static int waited = 0;
    const auto waitFor = [this](bool done, int maxTicks) {
        if (!done && ++waited < maxTicks) {
            --m_autotestStep;
            return true;
        }
        waited = 0;
        return false;
    };
    const auto ideasText = [this]() {
        QStringList items;
        for (const QVariant& v : m_ideas) {
            const QVariantMap i = v.toMap();
            items.append(i.value("media").toString() + QStringLiteral(":") + i.value("kind").toString() + QStringLiteral(":") + i.value("title").toString());
        }
        return QStringLiteral("[") + items.join(QStringLiteral("; ")) + QStringLiteral("]");
    };
    const QString savePath = qEnvironmentVariable("ATELIER_AUTOTEST_SAVE");
    static QString createdId;
    static QString createdPath;
    static QString snapshotAtBackup;
    static QString originalBefore;
    static int ideasBaseline = 0;
    const auto fileInfo = [&savePath]() {
        const QFileInfo f(savePath);
        return QString::number(f.size()) + QLatin1Char('/') + QString::number(f.lastModified().toMSecsSinceEpoch());
    };

    if (mode == QLatin1String("abasverify")) {
        autotestLog(QStringLiteral("V1 restaurada aberta: workId=") + m_workId + QStringLiteral(" ") + autotestSnapshot());
        finish();
        return;
    }

    if (m_busy && ++m_autotestWaitTicks < 600) {
        return;
    }
    m_autotestWaitTicks = 0;

    switch (m_autotestStep++) {
    case 0: {
        // Título com acento, barra e aspas: o nome do arquivo do backup tem de ser válido no Windows.
        if (MasterScore* masterScore = globalContext()->currentMasterNotation() ? globalContext()->currentMasterNotation()->masterScore() : nullptr) {
            masterScore->setMetaTag(u"workTitle", u"Sinfonia nº 1 / Ária: \"teste\"");
        }
        project::INotationProjectPtr project = globalContext()->currentProject();
        if (!savePath.isEmpty() && project) {
            const muse::Ret ret = project->save(muse::io::path_t(savePath), project::SaveMode::SaveAs, false);
            updateWorkSaved();
            autotestLog(QStringLiteral("A0 obra salva:       ") + savePath + QStringLiteral(" ok=") + yesNo(ret.success()));
        }
        autotestLog(QStringLiteral("A0 inicio:           workId=") + m_workId + QStringLiteral(" ") + autotestSnapshot());
        setIdeasFolder(qEnvironmentVariable("ATELIER_AUTOTEST_IDEIAS"));
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_NUVEM")) {
            setCloudFolder(qEnvironmentVariable("ATELIER_AUTOTEST_NUVEM"));
        }
    } break;
    case 1:
        if (waitFor(!m_ideasFolder.isEmpty() && (m_cloudFolder.isEmpty() == !qEnvironmentVariableIsSet("ATELIER_AUTOTEST_NUVEM")), 20)) {
            return;
        }
        autotestLog(QStringLiteral("A0 pastas:           ideias=") + m_ideasFolder + QStringLiteral(" nuvem=") + m_cloudFolder);
        refreshIdeas();
        break;
    case 2:
        if (waitFor(!m_ideas.isEmpty() || !m_ideasNotice.isEmpty(), 20)) {
            return;
        }
        ideasBaseline = static_cast<int>(m_ideas.size());
        autotestLog(QStringLiteral("A1 ideias da pasta:  total=") + QString::number(ideasBaseline) + QStringLiteral(" ") + ideasText()
                    + QStringLiteral(" aviso=[") + m_ideasNotice + QStringLiteral("]"));
        createIdea(QStringLiteral("Tema em ré menor para as trompas, entrada no compasso 5"));
        break;
    case 3: {
        if (waitFor(static_cast<int>(m_ideas.size()) > ideasBaseline, 20)) {
            return;
        }
        for (const QVariant& v : m_ideas) {
            const QVariantMap i = v.toMap();
            if (i.value("title").toString().startsWith(QStringLiteral("Tema em"))) {
                createdId = i.value("id").toString();
                createdPath = i.value("path").toString();
            }
        }
        autotestLog(QStringLiteral("A2 ideia criada:     total=") + QString::number(m_ideas.size()) + QStringLiteral(" ") + ideasText()
                    + QStringLiteral(" arquivoExiste=") + yesNo(QFileInfo::exists(createdPath)) + QStringLiteral(" status=[") + m_ideasStatus + QStringLiteral("]"));
        sendIdeaToChat(createdId);
    } break;
    case 4:
        autotestLog(QStringLiteral("A3 mandar ao chat:   caixaDePedido=[") + m_command + QStringLiteral("]"));
        archiveIdea(createdId);
        break;
    case 5:
        if (waitFor(static_cast<int>(m_ideas.size()) == ideasBaseline, 20)) {
            return;
        }
        autotestLog(QStringLiteral("A4 arquivada:        total=") + QString::number(m_ideas.size()) + QStringLiteral(" (esperado ") + QString::number(ideasBaseline)
                    + QStringLiteral(") arquivoAindaExiste=") + yesNo(QFileInfo::exists(createdPath)) + QStringLiteral(" ") + ideasText());
        originalBefore = fileInfo();
        snapshotAtBackup = autotestSnapshot();
        backupFromPanel();
        break;
    case 6: {
        if (waitFor(!m_backups.isEmpty() && !m_backupBusy, 25)) {
            return;
        }
        const QVariantMap first = m_backups.isEmpty() ? QVariantMap() : m_backups.first().toMap();
        autotestLog(QStringLiteral("A5 backup:           copias=") + QString::number(m_backups.size()) + QStringLiteral(" motivo=[") + first.value("reason").toString()
                    + QStringLiteral("] tamanho=") + first.value("size").toString() + QStringLiteral(" status=[") + m_backupsStatus
                    + QStringLiteral("] avisoNuvem=[") + m_backupsNotice + QStringLiteral("]"));
        autotestLog(QStringLiteral("  obra no backup:    ") + snapshotAtBackup);
        // A obra muda depois do backup: a cópia restaurada tem de ter o estado do backup, não o de agora.
        Score* score = notation->elements()->msScore();
        std::vector<Note*> notes = notesOf(score->firstSegment(SegmentType::ChordRest), 0, score->nstaves() * VOICES);
        if (!notes.empty()) {
            notation->interaction()->select({ notes.front() });
            notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);
        }
    } break;
    case 7:
        autotestLog(QStringLiteral("A6 obra editada:     ") + autotestSnapshot());
        restoreBackup(m_backups.isEmpty() ? QString() : m_backups.first().toMap().value("id").toString());
        break;
    case 8:
        if (waitFor(!m_restoredPath.isEmpty() && m_backupsStatus.contains(QStringLiteral("aberta em outra janela")), 20)) {
            return;
        }
        autotestLog(QStringLiteral("A7 restaurada:       arquivo=") + m_restoredPath + QStringLiteral(" existe=") + yesNo(QFileInfo::exists(m_restoredPath))
                    + QStringLiteral(" mesmaPasta=") + yesNo(QFileInfo(m_restoredPath).absolutePath() == QFileInfo(savePath).absolutePath()));
        autotestLog(QStringLiteral("  status=[") + m_backupsStatus + QStringLiteral("]"));
        autotestLog(QStringLiteral("  arquivo da obra antes/depois: ") + originalBefore + QStringLiteral(" / ") + fileInfo() + QStringLiteral(" intacto=")
                    + yesNo(originalBefore == fileInfo()));
        break;
    case 9:
        if (waitFor(false, 40)) {   // ~28 s para a outra janela abrir e registrar o V1 (o script confere o log)
            return;
        }
        finish();
        break;
    default: m_autotestTimer.stop(); break;
    }
}

//! Modos "semid" e "semidverify" (obra que ganhou um id e nunca o salvou). Rodam um depois do outro com o mesmo ATELIER_DADOS.
//! semid: grava a obra SEM a etiqueta `atelierId` (como uma obra antiga), faz um backup (o id só existe na memória) e confere
//! que a obra passou a "modificada" (o MuseScore vai oferecer salvar); NÃO salva, como quem escolhe "Não salvar".
//! semidverify: abre o mesmo arquivo (agora com um id novo) e confere que o backup da sessão anterior continua na lista,
//! achado pelo caminho do arquivo e marcado como "sessão anterior".
void AtelierBridge::autotestSemIdStep(const INotationPtr&)
{
    static const QString mode = qEnvironmentVariable("ATELIER_AUTOTEST_MODE");
    const auto yesNo = [](bool value) { return value ? QStringLiteral("sim") : QStringLiteral("nao"); };
    const auto finish = [this]() {
        autotestLog(QStringLiteral("=== teste automatico terminou ==="));
        m_autotestTimer.stop();
    };
    static int waited = 0;
    const auto waitFor = [this](bool done, int maxTicks) {
        if (!done && ++waited < maxTicks) {
            --m_autotestStep;
            return true;
        }
        waited = 0;
        return false;
    };
    const auto listText = [this]() {
        QStringList items;
        for (const QVariant& v : m_backups) {
            const QVariantMap c = v.toMap();
            items.append((c.value("previous").toBool() ? QStringLiteral("anterior:") : QStringLiteral("atual:")) + c.value("sourceFile").toString()
                         + QStringLiteral("/") + c.value("reason").toString());
        }
        return QStringLiteral("[") + items.join(QStringLiteral("; ")) + QStringLiteral("]");
    };
    project::INotationProjectPtr project = globalContext()->currentProject();
    const QString savePath = qEnvironmentVariable("ATELIER_AUTOTEST_SAVE");

    if (mode == QLatin1String("semidverify")) {
        switch (m_autotestStep++) {
        case 0:
            if (waitFor(!m_workId.isEmpty(), 20)) {
                return;
            }
            refreshBackups();
            break;
        case 1:
            if (waitFor(!m_backups.isEmpty(), 20)) {
                return;
            }
            autotestLog(QStringLiteral("S2 obra reaberta:    idNovo=") + m_workId + QStringLiteral(" copias=") + QString::number(m_backups.size()) + QStringLiteral(" ")
                        + listText() + QStringLiteral(" nota=[") + m_backupsInfo.left(60) + QStringLiteral("]"));
            finish();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }

    switch (m_autotestStep++) {
    case 0: {
        if (MasterScore* masterScore = globalContext()->currentMasterNotation() ? globalContext()->currentMasterNotation()->masterScore() : nullptr) {
            masterScore->setMetaTag(u"workTitle", u"Obra antiga sem identidade");
            masterScore->setMetaTag(u"atelierId", u"");   // como uma obra criada antes do Atelier
        }
        if (!savePath.isEmpty() && project) {
            const muse::Ret ret = project->save(muse::io::path_t(savePath), project::SaveMode::SaveAs, false);
            autotestLog(QStringLiteral("S0 obra salva sem id: ") + savePath + QStringLiteral(" ok=") + yesNo(ret.success()));
        }
        updateWork();   // a obra não tem id no arquivo: nasce um na memória
        autotestLog(QStringLiteral("S0 inicio:           idNaMemoria=") + m_workId + QStringLiteral(" modificada=") + yesNo(project && project->needSave().val));
    } break;
    case 1:
        backup()->backupNow(QStringLiteral("proposta aceita"));   // começa agora...
        backupFromPanel();                                         // ...e o do botão fica na fila atrás dele (tem de rodar também)
        break;
    case 2:
        if (waitFor(m_backups.size() >= 2 && !m_backupBusy, 30)) {
            return;
        }
        autotestLog(QStringLiteral("S1 backups feitos:   id=") + m_workId + QStringLiteral(" copias=") + QString::number(m_backups.size()) + QStringLiteral(" ") + listText()
                    + QStringLiteral(" modificada=") + yesNo(project && project->needSave().val) + QStringLiteral(" (esperado sim: o id so existe na memoria)")
                    + QStringLiteral(" status=[") + m_backupsStatus + QStringLiteral("]"));
        finish();   // não salva: é o "Não salvar"; o script mata o programa
        break;
    default: m_autotestTimer.stop(); break;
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
    if (mode == QLatin1String("chat") || mode == QLatin1String("chatverify")) {
        autotestChatStep(notation);
        return;
    }
    if (mode == QLatin1String("backup") || mode == QLatin1String("backupverify")) {
        autotestBackupStep(notation);
        return;
    }
    if (mode == QLatin1String("abas") || mode == QLatin1String("abasverify")) {
        autotestAbasStep(notation);
        return;
    }
    if (mode == QLatin1String("celular")) {
        autotestCelularStep(notation);
        return;
    }
    if (mode == QLatin1String("semid") || mode == QLatin1String("semidverify")) {
        autotestSemIdStep(notation);
        return;
    }
    if (mode == QLatin1String("ditado") || mode == QLatin1String("bigband") || mode == QLatin1String("bigbandverify")) {
        autotestOndaStep(notation);
        return;
    }
    if (mode == QLatin1String("inserir") || mode == QLatin1String("compor") || mode == QLatin1String("biblioteca")
        || mode == QLatin1String("voz") || mode == QLatin1String("reaper") || mode == QLatin1String("ferramentas") || mode == QLatin1String("qml") || mode == QLatin1String("qml2")
        || mode == QLatin1String("gravar")) {
        autotestFerramentasStep(notation);
        return;
    }
    if (mode == QLatin1String("learning")) {
        // Sugestão × versão final: envia, aceita, esconde o painel (versão final provisória, igual à sugestão: não fecha
        // a proposta), edita uma nota, envia de novo (a versão final da primeira vai ao cérebro e vale por cima da
        // provisória), edita de novo com a segunda pendente (aceita sozinha) e salva ou fecha (versão final da segunda).
        // Por fim, uma terceira proposta aceita e um compasso inserido antes da região: a versão final é descartada.
        // Use com um cérebro que devolve a seleção uma oitava acima (o pedido "learning" vale para os dois envios).
        // Com ATELIER_AUTOTEST_FORMATION (ids separados por vírgula, ex.: "violin,flute") o modo é Orquestrar com essa
        // formação (a guardada do compositor volta no fim): a proposta cria pautas e a região tem de seguir a ordem final.
        // Quem roda confere o pares.jsonl do cérebro.
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        const auto tracked = [this]() { return QStringLiteral("aceitasSemFinal=") + QString::number(m_acceptedLearning.size()) + QStringLiteral(" "); };
        static QString storedFormation;   // a formação guardada do compositor, devolvida no fim
        static int waited = 0;
        const QStringList formationIds = qEnvironmentVariable("ATELIER_AUTOTEST_FORMATION").split(QLatin1Char(','), Qt::SkipEmptyParts);
        const auto editFirstNote = [&notation]() {
            Score* score = notation->elements()->msScore();
            std::vector<Note*> notes = notesOf(score->firstSegment(SegmentType::ChordRest), 0, score->nstaves() * VOICES);
            if (!notes.empty()) {
                notation->interaction()->select({ notes.front() });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);   // sobe um semitom
            }
        };
        switch (m_autotestStep++) {
        case 0:
            if (!formationIds.isEmpty() && m_instruments.isEmpty() && ++waited < 30) {   // espera a lista de instrumentos
                --m_autotestStep;
                return;
            }
            autotestLog(QStringLiteral("L0 inicio:           ") + tracked() + autotestSnapshot() + QStringLiteral(" ordem=[") + partOrderText(notation) + QStringLiteral("]"));
            if (formationIds.isEmpty()) {
                setMode(MODE_EDIT);
            } else {
                storedFormation = QSettings().value(SETTINGS_FORMATION).toString();
                clearFormation();
                for (const QString& id : formationIds) {
                    adjustFormation(id, 1);
                }
                setMode(MODE_ORCHESTRATE);
                autotestLog(QStringLiteral("  formacao: ") + formationSummary());
            }
            autotestSelect(notation);
            break;
        case 1: setCommand(QStringLiteral("learning")); sendSelection(); break;
        case 2:
            autotestLog(QStringLiteral("L1 apos enviar:      ") + tracked() + autotestSnapshot() + QStringLiteral(" ordem=[") + partOrderText(notation) + QStringLiteral("]"));
            autotestLog(QStringLiteral("  painel: ") + m_explanation.left(300).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            acceptProposal();
            break;
        case 3:
            autotestLog(QStringLiteral("L2 apos aceitar:     ") + tracked() + autotestSnapshot());
            flushLearning();   // o painel foi escondido (outra aba): não pode fechar a proposta
            break;
        case 4:
            autotestLog(QStringLiteral("L2b painel escondido: ") + tracked() + autotestSnapshot());
            editFirstNote();
            break;
        case 5:
            autotestLog(QStringLiteral("L3 apos editar nota: ") + tracked() + autotestSnapshot());
            autotestSelect(notation);
            sendSelection();   // manda a versão final da primeira e pede a segunda proposta
            break;
        case 6:
            autotestLog(QStringLiteral("L4 apos reenviar:    ") + tracked() + autotestSnapshot());
            autotestLog(QStringLiteral("  painel: ") + m_explanation.left(300).replace(QLatin1Char('\n'), QLatin1Char(' ')));
            editFirstNote();   // com a segunda pendente: aceita sozinha
            break;
        case 7: {
            autotestLog(QStringLiteral("L5 aceita por edicao: ") + tracked() + autotestSnapshot());
            // Com ATELIER_AUTOTEST_SAVE (.mscz), é o salvar da obra que dispara a versão final; sem ele, o fechar do painel.
            const QString savePath = qEnvironmentVariable("ATELIER_AUTOTEST_SAVE");
            project::INotationProjectPtr project = globalContext()->currentProject();
            if (!savePath.isEmpty() && project) {
                const muse::Ret ret = project->save(muse::io::path_t(savePath), project::SaveMode::SaveAs, false);
                autotestLog(QStringLiteral("  obra salva: ok=") + (ret.success() ? QStringLiteral("sim") : QStringLiteral("nao")));
            } else {
                finalizeLearning();   // o que o salvar faz
            }
        } break;
        case 8:
            autotestLog(QStringLiteral("L6 apos salvar:      ") + tracked() + autotestSnapshot() + QStringLiteral(" ordem=[") + partOrderText(notation) + QStringLiteral("]"));
            autotestSelect(notation);
            sendSelection();   // terceira proposta
            break;
        case 9:
            autotestLog(QStringLiteral("L7 terceira proposta: ") + tracked() + autotestSnapshot());
            acceptProposal();
            break;
        case 10:
            autotestLog(QStringLiteral("L8 terceira aceita:  ") + tracked() + autotestSnapshot() + QStringLiteral(" compassos=") + QString::number(notation->elements()->msScore()->nmeasures()));
            notation->interaction()->addBoxes(BoxType::Measure, 1, AddBoxesTarget::AtStartOfScore);   // compasso novo antes da região
            break;
        case 11:
            autotestLog(QStringLiteral("L9 compasso inserido: ") + tracked() + autotestSnapshot() + QStringLiteral(" compassos=") + QString::number(notation->elements()->msScore()->nmeasures()));
            finalizeLearning();   // a região mudou de lugar: a versão final tem de ser descartada
            break;
        case 12:
            autotestLog(QStringLiteral("L10 apos tentar fechar: ") + tracked());
            if (!formationIds.isEmpty()) {
                clearFormation();
                QSettings().setValue(SETTINGS_FORMATION, storedFormation);
            }
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
                QCoreApplication::quit();
            }
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
    if (mode == QLatin1String("ordem")) {
        // Pautas novas entram na ordem orquestral, pianos embaixo (use com um cérebro de mentira que
        // devolve add_part de violino, flauta e trompa; o pedido "semnovas" devolve só uma troca de compassos).
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        const auto order = [&notation]() { return QStringLiteral("ordem=[") + partOrderText(notation) + QStringLiteral("] "); };
        switch (m_autotestStep++) {
        case 0:
            autotestLog(QStringLiteral("O0 inicio:           ") + order() + autotestSnapshot());
            autotestSelect(notation);
            break;
        case 1: setCommand(QStringLiteral("ordem")); sendSelection(); break;
        case 2:
            autotestLog(QStringLiteral("O1 apos aplicar:     ") + order() + autotestSnapshot());
            rejectProposal();
            break;
        case 3:
            autotestLog(QStringLiteral("O2 apos rejeitar:    ") + order() + autotestSnapshot());
            autotestSelect(notation);
            sendSelection();
            break;
        case 4:
            autotestLog(QStringLiteral("O3 apos reenviar:    ") + order() + autotestSnapshot());
            acceptProposal();
            break;
        case 5:
            autotestLog(QStringLiteral("O4 apos aceitar:     ") + order() + autotestSnapshot());
            notation->interaction()->undo();
            break;
        case 6: {
            autotestLog(QStringLiteral("O5 apos 1 Ctrl+Z:    ") + order() + autotestSnapshot());
            // Pautas postas à mão fora de ordem: uma proposta que não cria pautas não pode reordenar.
            QString addError;
            setApplying(true);
            addPart(notation, QStringLiteral("violin"), addError);
            addPart(notation, QStringLiteral("flute"), addError);
            setApplying(false);
            autotestLog(QStringLiteral("O6 pautas a mao:     ") + order() + autotestSnapshot() + addError);
            autotestSelect(notation);
        } break;
        case 7: setCommand(QStringLiteral("semnovas")); sendSelection(); break;
        case 8:
            autotestLog(QStringLiteral("O7 sem pautas novas: ") + order() + autotestSnapshot());
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
    if (mode == QLatin1String("dividida")) {
        // Pautas divididas (use com um cérebro de mentira que devolve add_part com players e staff_name).
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        const auto state = [&notation]() {
            return QStringLiteral("nomes=[") + partNamesText(notation) + QStringLiteral("] formas=[") + partShapeText(notation) + QStringLiteral("] ");
        };
        static QString storedFormation;   // a formação guardada do compositor, devolvida no fim
        static int waited = 0;
        switch (m_autotestStep++) {
        case 0:
            if (m_instruments.isEmpty() && ++waited < 30) {   // espera a lista de instrumentos do cérebro
                --m_autotestStep;
                return;
            }
            autotestLog(QStringLiteral("D0 inicio:           ") + state() + autotestSnapshot());
            autotestSelect(notation);
            break;
        case 1: {
            // Formação: flauta 2 (2 por pauta, padrão), trompa 4 (trocada para 1 por pauta), violino 2 (não divide:
            // o pedido de 2 por pauta é ignorado), oboé 1 (2 por pauta, padrão).
            storedFormation = QSettings().value(SETTINGS_FORMATION).toString();
            clearFormation();
            adjustFormation(QStringLiteral("flute"), 2);
            adjustFormation(QStringLiteral("horn_f"), 4);
            adjustFormation(QStringLiteral("violin"), 2);
            adjustFormation(QStringLiteral("oboe"), 1);
            setPerStaff(QStringLiteral("horn_f"), 1);
            setPerStaff(QStringLiteral("violin"), 2);
            autotestLog(QStringLiteral("D1 formacao:         ") + formationSummary());
            autotestLog(QStringLiteral("  guardada: ") + QSettings().value(SETTINGS_FORMATION).toString());
            m_counts.clear();
            m_perStaff.clear();
            loadStoredFormation();
            autotestLog(QStringLiteral("  relida das configuracoes: ") + formationSummary());
            setFormation(formation());   // o mesmo caminho de uma formação salva
            autotestLog(QStringLiteral("  recarregada como salva:   ") + formationSummary());
            setCommand(QStringLiteral("dividida"));
            sendSelection();
        } break;
        case 2:
            autotestLog(QStringLiteral("D2 apos aplicar:     ") + state() + autotestSnapshot());
            rejectProposal();
            break;
        case 3:
            autotestLog(QStringLiteral("D3 apos rejeitar:    ") + state() + autotestSnapshot());
            clearFormation();
            QSettings().setValue(SETTINGS_FORMATION, storedFormation);
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
    if (mode == QLatin1String("ordem2")) {
        // Ficha "p0" resolvida antes de criar pautas: a partitura começa com violino (p0) e piano, na ordem
        // "Orquestra" automática; o cérebro de mentira manda criar a flauta ANTES de trocar os compassos de p0.
        if (m_busy && ++m_autotestWaitTicks < 600) {
            return;
        }
        m_autotestWaitTicks = 0;
        const auto order = [&notation]() {
            return QStringLiteral("ordem=[") + partOrderText(notation) + QStringLiteral("] notas=[") + partNoteCountsText(notation) + QStringLiteral("] ");
        };
        switch (m_autotestStep++) {
        case 0: {
            INotationPartsPtr parts = notation->parts();
            PartInstrumentList list;
            PartInstrument violin;
            violin.instrumentTemplate = instrumentsRepository()->instrumentTemplate(u"violin");
            violin.isExistingPart = false;
            list.push_back(violin);
            for (const Part* part : notation->elements()->msScore()->parts()) {
                PartInstrument existing;
                existing.partId = part->id();
                existing.isExistingPart = true;
                list.push_back(existing);
            }
            parts->setParts(list, instrumentsRepository()->order(ORCHESTRAL_ORDER_ID));
            autotestLog(QStringLiteral("P0 violino em p0:    ") + order() + QStringLiteral("ordemAutomatica=")
                        + (parts->scoreOrder().isCustom() ? QStringLiteral("nao") : QStringLiteral("sim")) + QStringLiteral(" ") + autotestSnapshot());
            autotestSelect(notation);
        } break;
        case 1: setCommand(QStringLiteral("fichas")); sendSelection(); break;
        case 2:
            autotestLog(QStringLiteral("P1 apos aplicar:     ") + order() + autotestSnapshot());
            rejectProposal();
            break;
        case 3:
            autotestLog(QStringLiteral("P2 apos rejeitar:    ") + order() + autotestSnapshot());
            autotestLog(QStringLiteral("=== teste automatico terminou ==="));
            m_autotestTimer.stop();
            break;
        default: m_autotestTimer.stop(); break;
        }
        return;
    }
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
        autotestLog(QStringLiteral("4 apos aceitar:      ") + autotestSnapshot() + QStringLiteral(" aceitasSemFinal=") + QString::number(m_acceptedLearning.size()));
        notation->interaction()->undo();
        break;
    case 6:
        autotestLog(QStringLiteral("5 apos 1 Ctrl+Z:     ") + autotestSnapshot());
        if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ADDPART")) {
            QString addError;
            setApplying(true);
            Part* added = addPart(notation, qEnvironmentVariable("ATELIER_AUTOTEST_ADDPART"), addError);
            setApplying(false);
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
