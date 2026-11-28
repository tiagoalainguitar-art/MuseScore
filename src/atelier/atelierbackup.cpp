/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#include "atelierbackup.h"

#include <utility>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>

#include "engraving/dom/chord.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/note.h"
#include "engraving/dom/score.h"
#include "engraving/dom/segment.h"

#include "notation/imasternotation.h"
#include "notation/inotation.h"
#include "notation/inotationinteraction.h"
#include "notation/notationtypes.h"

using namespace mu::atelier;
using namespace mu::engraving;
using namespace mu::notation;

namespace {
//! A etiqueta, dentro do arquivo da obra, que guarda a identidade do caderno (a mesma que a ponte do painel usa).
const muse::String WORK_ID_TAG = u"atelierId";

//! Só para o teste automático: a mesma linha de registro que a ponte do painel escreve.
bool testModeIs(const char* mode)
{
    return qEnvironmentVariableIsSet("ATELIER_AUTOTEST") && qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String(mode);
}

bool testLogsBackup()
{
    return testModeIs("backup") || testModeIs("abas");
}

void testLog(const QString& line)
{
    const QString dir = qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Atelier/logs");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/autotest.log"));
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        file.write((line + QStringLiteral("\n")).toUtf8());
    }
}
}

AtelierBackup::AtelierBackup(const muse::modularity::ContextPtr& iocCtx)
    : QObject(nullptr), muse::Contextable(iocCtx)
{
    // O cérebro só existe neste computador: nunca passar por proxy.
    m_network.setProxy(QNetworkProxy::NoProxy);
    m_brainUrl = qEnvironmentVariable("ATELIER_BRAIN_URL", QStringLiteral("http://127.0.0.1:8765"));
}

AtelierBackup::~AtelierBackup() = default;

void AtelierBackup::init()
{
    if (m_started) {
        return;
    }
    m_started = true;

    // Ganchos de fechar: o evento de fechar da janela principal (filtro, que nunca consome o evento) e as ações
    // "file-close" e "quit", todos anteriores ao fechamento da obra.
    qApp->installEventFilter(this);
    dispatcher()->preDispatch().onReceive(this, [this](const muse::actions::ActionCode& code) {
        if (code == "file-close" || code == "quit") {
            backupBeforeClosing();
        }
    });

    // A cada 10 minutos, se a obra mudou. ATELIER_BACKUP_INTERVAL_MS troca o intervalo (só para o teste automático).
    const int interval = qEnvironmentVariableIntValue("ATELIER_BACKUP_INTERVAL_MS");
    m_timer.setInterval(interval > 0 ? interval : BACKUP_INTERVAL_MS);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        if (m_dirty) {
            backupNow(QStringLiteral("a cada 10 minutos"));
        }
    });
    m_timer.start();

    // currentMasterNotationChanged() e currentProjectChanged() são a mesma notificação: uma assinatura só.
    globalContext()->currentMasterNotationChanged().onNotify(this, [this]() { watchProject(); });
    globalContext()->currentNotationChanged().onNotify(this, [this]() { watchNotation(); });
    watchProject();
    watchNotation();
}

void AtelierBackup::deinit()
{
    m_started = false;
    m_timer.stop();
    m_testTimer.stop();
    qApp->removeEventFilter(this);
}

// ------------------------------------------------------------------ identidade da obra

QString AtelierBackup::ensureWorkId()
{
    IMasterNotationPtr master = globalContext()->currentMasterNotation();
    MasterScore* masterScore = master ? master->masterScore() : nullptr;
    if (!masterScore) {
        return QString();
    }
    // A identidade da obra mora dentro do arquivo (etiqueta da partitura): sobrevive a renomear e mover.
    QString id = masterScore->metaTag(WORK_ID_TAG).toQString();
    if (id.isEmpty()) {
        id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        masterScore->setMetaTag(WORK_ID_TAG, muse::String::fromQString(id));
        m_unpersistedIds.insert(id);
    }
    return id;
}

void AtelierBackup::ensureWorkIdSaved()
{
    const QString id = ensureWorkId();
    if (id.isEmpty() || !m_unpersistedIds.contains(id)) {
        return;
    }
    m_unpersistedIds.remove(id);
    project::INotationProjectPtr project = globalContext()->currentProject();
    if (project) {
        project->markAsUnsaved();   // o id só existe na memória: a obra passa a "modificada" para o MuseScore oferecer salvar
    }
}

// ------------------------------------------------------------------ o que a obra mudou

void AtelierBackup::watchProject()
{
    project::INotationProjectPtr old = m_watchedProject.lock();
    if (old) {
        old->needSave().notification.disconnect(this);
        old->saveComplited().disconnect(this);
    }
    project::INotationProjectPtr project = globalContext()->currentProject();
    m_watchedProject = project;
    if (project != old) {
        m_dirty = false;   // outra obra: ainda não mudou nada desde que foi aberta
        m_queuedReasons.clear();   // um pedido na fila era da obra de antes (ex.: "proposta aceita"): não pode copiar a obra nova
    }
    if (project) {
        // Salvar grava a identidade no arquivo: a partir daí ela não é mais "só da memória".
        project->saveComplited().onReceive(this, [this](const muse::io::path_t&, project::SaveMode mode) {
            if (mode == project::SaveMode::Save || mode == project::SaveMode::SaveAs) {
                m_unpersistedIds.clear();
            }
        });
        // Mudanças que não passam pela pilha de desfazer também marcam a obra como "mudou desde o último backup".
        project->needSave().notification.onNotify(this, [this]() {
            project::INotationProjectPtr current = globalContext()->currentProject();
            if (current && current->needSave().val) {
                m_dirty = true;
            }
        });
    }
}

void AtelierBackup::watchNotation()
{
    INotationPtr notation = globalContext()->currentNotation();
    if (notation == m_watchedNotation.lock()) {
        return;
    }
    m_watchedNotation = notation;
    if (!notation) {
        return;
    }
    notation->undoStack()->stackChanged().onNotify(this, [this]() {
        if (!m_ignoreChanges) {
            m_dirty = true;   // a obra mudou desde o último backup
        }
    }, Asyncable::Mode::SetReplace);
}

// ------------------------------------------------------------------ backup
// "Ao fechar": com o programa já fechando (QCoreApplication::closingDown) não se faz nada. Os ganchos são anteriores ao
// fechamento. O pedido ao cérebro é assíncrono e, se a obra estiver modificada, a pergunta "salvar antes de fechar?"
// mantém o programa vivo (com o laço de eventos rodando) tempo de sobra para o backup terminar. Se a obra fechar antes
// da resposta do cérebro, o backup é deixado de lado e anotado no registro.

void AtelierBackup::note(const QString& line)
{
    if (line == m_lastNote) {
        return;   // o mesmo aviso em fila (cérebro desligado, por exemplo) não enche o registro
    }
    m_lastNote = line;
    qWarning().noquote() << "[Atelier backup]" << line;

    const QString dir = qEnvironmentVariable("LOCALAPPDATA") + QStringLiteral("/Atelier/logs");
    QDir().mkpath(dir);
    QFile file(dir + QStringLiteral("/backup.log"));
    if (file.open(QIODevice::Append | QIODevice::Text)) {
        file.write((QDateTime::currentDateTime().toString(Qt::ISODate) + QLatin1Char(' ') + line + QLatin1Char('\n')).toUtf8());
    }
    if (testLogsBackup()) {
        testLog(QStringLiteral("  [backup] ") + line);
    }
}

void AtelierBackup::requestBackup(const QString& reason)
{
    // Adiado: nunca grava a obra no meio de uma edição ou de uma notificação.
    QTimer::singleShot(0, this, [this, reason]() { startBackup({ reason }); });
}

void AtelierBackup::backupBeforeClosing()
{
    if (QCoreApplication::closingDown() || !m_dirty) {
        return;
    }
    backupNow(QStringLiteral("ao fechar"));
}

bool AtelierBackup::eventFilter(QObject* watched, QEvent* event)
{
    const QEvent::Type type = event->type();
    // Só a janela principal conta: fechar uma caixa de diálogo não é fechar a obra.
    const bool mainWindowClosing = type == QEvent::Close && mainWindow() && watched == mainWindow()->qWindow();
    if (mainWindowClosing || type == QEvent::Quit) {
        backupBeforeClosing();
    }
    return false;   // só observa: o fechamento segue o caminho normal do MuseScore
}

void AtelierBackup::finish(bool ok, const QString& text, const std::weak_ptr<project::INotationProject>& project, const QString& userText)
{
    m_running = false;
    m_lastFinishedReasons = std::exchange(m_runningReasons, QStringList());
    m_lastFailure = ok ? QString() : (userText.isEmpty() ? tr("Não consegui gravar a cópia da obra agora.") : userText);
    if (ok) {
        ++m_done;
    } else if (project.lock() && project.lock() == globalContext()->currentProject()) {
        m_dirty = true;   // a próxima volta do relógio tenta de novo (só se a obra ainda é a mesma: a marca não vaza para a próxima)
    }
    note(text);

    if (QCoreApplication::closingDown()) {
        return;
    }
    m_backupsChanged.notify();
    const QStringList queued = std::exchange(m_queuedReasons, QStringList());
    if (!queued.isEmpty()) {
        QTimer::singleShot(0, this, [this, queued]() { startBackup(queued); });   // um backup só cobre todos os pedidos da fila
    }
}

void AtelierBackup::backupNow(const QString& reason)
{
    startBackup({ reason });
}

void AtelierBackup::startBackup(const QStringList& reasons)
{
    if (QCoreApplication::closingDown() || reasons.isEmpty()) {
        return;   // o programa está se desmontando: nada de rede nem de gravação
    }
    if (m_running) {
        for (const QString& reason : reasons) {   // a fila guarda todos os pedidos: o backup seguinte já leva tudo o que mudou
            if (!m_queuedReasons.contains(reason)) {
                m_queuedReasons.append(reason);
            }
        }
        return;
    }
    const QString reason = reasons.first();
    project::INotationProjectPtr project = globalContext()->currentProject();
    IMasterNotationPtr master = globalContext()->currentMasterNotation();
    const QString workId = ensureWorkId();
    if (!project || !master || workId.isEmpty()) {
        // Nenhuma obra aberta: quem pediu (o botão do painel) precisa de uma resposta, nunca de silêncio.
        m_lastFinishedReasons = reasons;
        m_lastFailure = tr("Abra uma partitura primeiro.");
        m_backupsChanged.notify();
        return;
    }
    ensureWorkIdSaved();   // o id vai para o backup e para o cérebro: a obra tem de guardá-lo no arquivo

    QString title = master->notation()->workTitle().trimmed();
    if (title.isEmpty()) {
        title = project->displayName();
    }
    const std::weak_ptr<project::INotationProject> weakProject = project;
    m_running = true;
    m_runningReasons = reasons;
    m_dirty = false;   // o que a obra tem agora entra neste backup; se falhar, volta a ficar marcada

    // O arquivo da obra entra no pedido: se a obra perder a identidade (id que nunca foi salvo), as cópias ainda se acham por ele.
    const QString filePath = project->path().toQString();
    const QString sourcePath = QFileInfo(filePath).isAbsolute() ? QDir::toNativeSeparators(filePath) : QString();
    post(QStringLiteral("/v1/backup/prepare"), { { "work_id", workId }, { "title", title }, { "reason", reason }, { "source_path", sourcePath } },
         [this, weakProject](int status, const QJsonDocument& json) {
        const QString path = json.object().value(QStringLiteral("path")).toString();
        if (status != 200 || path.isEmpty()) {
            finish(false, QStringLiteral("backup nao feito: ") + apiError(status, json), weakProject, apiError(status, json));
            return;
        }
        // A resposta pode demorar: confere de novo que a obra continua aberta e que o programa não está fechando.
        project::INotationProjectPtr project = weakProject.lock();
        if (QCoreApplication::closingDown() || !project || project != globalContext()->currentProject()) {
            QFile::remove(path);
            finish(false, QStringLiteral("backup nao feito: a obra foi fechada antes da gravacao"), weakProject,
                   tr("A obra foi fechada antes de o backup terminar."));
            return;
        }

        bool written = false;
        QString failure;
        // ATELIER_AUTOTEST_SAVEROUTE (só para o teste): usa o caminho do `save` mesmo com a obra tendo caminho, porque o
        // MuseScore não deixa uma obra aberta sem caminho (a obra nova usa o título como caminho) para exercitar esta via.
        if (project->path().empty() || qEnvironmentVariableIsSet("ATELIER_AUTOTEST_SAVEROUTE")) {
            // Obra sem arquivo: writeToDevice não serve (precisa do caminho da obra). `save` com um caminho explícito e o
            // modo AutoSave (o mesmo que o salvamento automático do MuseScore usa para obras novas) grava só neste
            // caminho: não chama markAsSaved (o caminho, o "modificada" e a pilha de desfazer ficam como estão).
            // Barras normais: o nome do arquivo principal dentro do .mscz sai do último componente do caminho.
            const muse::Ret ret = project->save(muse::io::path_t(QDir::fromNativeSeparators(path)), project::SaveMode::AutoSave, false);
            written = ret.success();
            failure = QString::fromStdString(ret.toString());
        } else {
            QFile file(path);
            written = file.open(QIODevice::WriteOnly | QIODevice::Truncate);
            failure = QStringLiteral("nao consegui abrir o arquivo do backup");
            if (written) {
                const muse::Ret ret = project->writeToDevice(&file);
                written = ret.success() && file.flush() && file.error() == QFileDevice::NoError;
                failure = ret.success() ? QStringLiteral("nao consegui gravar o arquivo do backup") : QString::fromStdString(ret.toString());
                file.close();
            }
        }
        if (!written) {
            QFile::remove(path);
            finish(false, QStringLiteral("backup nao feito: ") + failure, weakProject);
            return;
        }

        const QString name = QFileInfo(path).fileName();
        post(QStringLiteral("/v1/backup/commit"), { { "path", path } }, [this, name, weakProject](int status, const QJsonDocument& json) {
            if (status == 200) {
                finish(true, QStringLiteral("backup feito: ") + name, weakProject);
            } else {
                finish(false, QStringLiteral("backup nao confirmado: ") + apiError(status, json), weakProject, apiError(status, json));
            }
        });
    });
}

// ------------------------------------------------------------------ conversa com o cérebro

void AtelierBackup::post(const QString& path, const QJsonObject& body, ApiCallback done)
{
    QNetworkRequest request(QUrl(m_brainUrl + path));
    request.setTransferTimeout(API_TIMEOUT_MS);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    QNetworkReply* reply = m_network.post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    connect(reply, &QNetworkReply::finished, this, [reply, done]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        done(status, QJsonDocument::fromJson(reply->readAll()));
    });
}

QString AtelierBackup::apiError(int status, const QJsonDocument& json)
{
    if (status == 0) {
        return tr("Não consegui falar com o cérebro. Abra o Atelier pelo atalho que liga o cérebro.");
    }
    const QString message = json.object().value(QStringLiteral("erro")).toString();
    return message.isEmpty() ? tr("O cérebro respondeu com erro (%1).").arg(status) : message;
}

// ------------------------------------------------------------------ teste automático (só com ATELIER_AUTOTEST)
// Com o painel do Atelier fechado a ponte deixa de existir; este roteiro roda no próprio serviço e mostra que o backup
// continua: edita uma nota e espera o relógio fazer o backup "a cada 10 minutos" (use ATELIER_BACKUP_INTERVAL_MS=3000).

void AtelierBackup::autotestWithoutPanel()
{
    if (!qEnvironmentVariableIsSet("ATELIER_AUTOTEST") || m_testTimer.isActive()) {
        return;
    }
    m_testStep = 0;
    m_testWait = 0;
    connect(&m_testTimer, &QTimer::timeout, this, [this]() {
        const INotationPtr notation = globalContext()->currentNotation();
        if (!notation) {
            m_testTimer.stop();
            return;
        }
        const auto finishTest = [this]() {
            testLog(QStringLiteral("=== teste automatico terminou ==="));
            m_testTimer.stop();
            if (qEnvironmentVariableIsSet("ATELIER_AUTOTEST_QUIT")) {
                QCoreApplication::quit();
            }
        };
        switch (m_testStep++) {
        case 0:
        case 1:
        case 2:   // dá tempo de o painel sumir de verdade (a ponte é destruída)
            break;
        case 3: {
            m_testBaseline = m_done;
            project::INotationProjectPtr project = globalContext()->currentProject();
            testLog(QStringLiteral("P0 sem painel:       workId=") + ensureWorkId() + QStringLiteral(" backupsFeitos=") + QString::number(m_done)
                    + QStringLiteral(" modificada=") + (project && project->needSave().val ? QStringLiteral("sim") : QStringLiteral("nao")));
            Score* score = notation->elements()->msScore();
            Note* first = nullptr;
            for (track_idx_t track = 0; track < score->nstaves() * VOICES && !first; ++track) {
                EngravingItem* e = score->firstSegment(SegmentType::ChordRest)->element(track);
                if (e && e->isChord() && !toChord(e)->notes().empty()) {
                    first = toChord(e)->notes().front();
                }
            }
            if (first) {
                notation->interaction()->select({ first });
                notation->interaction()->movePitch(MoveDirection::Up, PitchMode::CHROMATIC);   // uma edição de verdade
            }
        } break;
        case 4:
            if (!(m_done > m_testBaseline && !m_running) && ++m_testWait < 25) {
                --m_testStep;
                return;
            }
            testLog(QStringLiteral("P1 sem painel, apos editar: backups novos=") + QString::number(m_done - m_testBaseline) + QStringLiteral(" (esperado 1)"));
            break;
        default:
            finishTest();
            break;
        }
    });
    m_testTimer.start(700);
}
