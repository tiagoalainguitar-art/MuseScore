/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <memory>

#include <functional>
#include <vector>

#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <qqmlintegration.h>

#include "actions/iactionsdispatcher.h"
#include "async/asyncable.h"
#include "modularity/ioc.h"
#include "ui/imainwindow.h"

#include "context/iglobalcontext.h"
#include "notation/iinstrumentsrepository.h"
#include "project/inotationproject.h"
#include "project/inotationwritersregister.h"
#include "project/iprojectcreator.h"

class QEvent;
class QJsonDocument;
class QNetworkReply;

namespace mu::engraving {
class Part;
class Score;
}

namespace mu::atelier {
//! Ponte entre o painel do Atelier e o cérebro (servidor local em 127.0.0.1:8765):
//!  - indicador de conexão (GET /health a cada 5 s);
//!  - envia a seleção atual (POST /v1/proposal);
//!  - aplica a proposta numa única ação de desfazer, com as notas novas coloridas;
//!  - Aceitar tira a cor, Rejeitar desfaz tudo;
//!  - identidade da obra (`atelierId`, guardada dentro do arquivo), caderno (conversa e decisões),
//!    formação (instrumentos escolhidos) e gasto do mês.
class AtelierBridge : public QObject, public muse::Contextable, public muse::async::Asyncable
{
    Q_OBJECT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY connectedChanged)
    Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY commandChanged)
    Q_PROPERTY(QString explanation READ explanation NOTIFY explanationChanged)
    Q_PROPERTY(bool hasProposal READ hasProposal NOTIFY hasProposalChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

    Q_PROPERTY(QString workId READ workId NOTIFY workIdChanged)
    Q_PROPERTY(bool workSaved READ workSaved NOTIFY workSavedChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(QVariantList decisions READ decisions NOTIFY decisionsChanged)
    Q_PROPERTY(QString notebookNotice READ notebookNotice NOTIFY notebookNoticeChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QVariantList instruments READ instruments NOTIFY instrumentsChanged)
    Q_PROPERTY(QVariantList formation READ formation WRITE setFormation NOTIFY formationChanged)
    Q_PROPERTY(QString formationSummary READ formationSummary NOTIFY formationChanged)
    Q_PROPERTY(QVariantList savedFormations READ savedFormations NOTIFY savedFormationsChanged)
    Q_PROPERTY(QString formationNotice READ formationNotice NOTIFY formationNoticeChanged)
    Q_PROPERTY(QString monthSpend READ monthSpend NOTIFY monthSpendChanged)

    QML_ELEMENT

    muse::ContextInject<context::IGlobalContext> globalContext = { this };
    muse::ContextInject<notation::IInstrumentsRepository> instrumentsRepository = { this };
    muse::ContextInject<project::INotationWritersRegister> writers = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };
    muse::ContextInject<muse::ui::IMainWindow> mainWindow = { this };
    muse::GlobalInject<project::IProjectCreator> projectCreator;

public:
    explicit AtelierBridge(QObject* parent = nullptr);
    ~AtelierBridge() override;

    bool connected() const { return m_connected; }
    QString statusText() const;
    QString command() const { return m_command; }
    void setCommand(const QString& command);
    QString explanation() const { return m_explanation; }
    bool hasProposal() const { return m_hasProposal; }
    bool busy() const { return m_busy; }

    QString workId() const { return m_workId; }
    bool workSaved() const { return m_workSaved; }
    QVariantList messages() const;
    QVariantList decisions() const { return m_decisions; }
    QString notebookNotice() const { return m_notebookNotice; }
    QString mode() const { return m_mode; }
    void setMode(const QString& mode);
    QVariantList instruments() const { return m_instruments; }
    QVariantList formation() const;
    void setFormation(const QVariantList& items);
    QString formationSummary() const;
    QVariantList savedFormations() const { return m_savedFormations; }
    QString formationNotice() const { return m_formationNotice; }
    QString monthSpend() const { return m_monthSpend; }

    Q_INVOKABLE void refreshHealth();
    Q_INVOKABLE void sendSelection();
    Q_INVOKABLE void cancelRequest();
    Q_INVOKABLE void acceptProposal();
    Q_INVOKABLE void rejectProposal();
    Q_INVOKABLE void flushLearning();   // o painel foi escondido: manda uma versão final provisória (não fecha a proposta)
    Q_INVOKABLE void backupNow(const QString& reason);   // grava uma cópia da obra na pasta de backups do cérebro (sem salvar a obra)

    // obra e caderno
    Q_INVOKABLE void loadWork();
    Q_INVOKABLE void addDecision(const QString& text);
    Q_INVOKABLE void removeDecision(const QString& id);

    // formação
    Q_INVOKABLE int formationCount(const QString& instrumentId) const;
    Q_INVOKABLE void adjustFormation(const QString& instrumentId, int delta);
    Q_INVOKABLE int formationPerStaff(const QString& instrumentId) const;   // 1 ou 2 instrumentistas por pauta
    Q_INVOKABLE void setPerStaff(const QString& instrumentId, int perStaff);
    Q_INVOKABLE void clearFormation();
    Q_INVOKABLE void loadSavedFormation(const QString& name);
    Q_INVOKABLE void saveFormation(const QString& name);
    Q_INVOKABLE void deleteFormation(const QString& name);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   // janela fechando: última chance de um backup

signals:
    void connectedChanged();
    void commandChanged();
    void explanationChanged();
    void hasProposalChanged();
    void busyChanged();
    void workIdChanged();
    void workSavedChanged();
    void messagesChanged();
    void decisionsChanged();
    void decisionAdded();   // a decisão foi gravada no caderno (a tela pode limpar o campo)
    void notebookNoticeChanged();
    void modeChanged();
    void instrumentsChanged();
    void formationChanged();
    void savedFormationsChanged();
    void formationNoticeChanged();
    void monthSpendChanged();

private:
    static constexpr int POLL_INTERVAL_MS = 5000;
    static constexpr int HEALTH_TIMEOUT_MS = 3000;
    static constexpr int PROPOSAL_TIMEOUT_MS = 90000;
    static constexpr int API_TIMEOUT_MS = 10000;
    static constexpr int MAX_INSTRUMENT_COUNT = 8;
    static constexpr int BACKUP_INTERVAL_MS = 10 * 60 * 1000;   // a cada 10 minutos, se a obra mudou
    static constexpr size_t MAX_TRACKED_PROPOSALS = 20;   // aceitas sem versão final que a ponte acompanha

    void setConnected(bool connected, const QString& model = QString());
    void setExplanation(const QString& text);
    void setBusy(bool busy);
    void setHasProposal(bool has);
    void onHealthFinished(QNetworkReply* reply);

    // envio
    bool exportMusicXml(const notation::INotationPtr& notation, QString& musicXml, QString& error) const;
    QJsonObject buildRequest(const notation::INotationPtr& notation, QString& error) const;
    void onProposalFinished(QNetworkReply* reply);

    // aplicação da proposta
    bool applyProposal(const notation::INotationPtr& notation, const QJsonObject& proposal, QString& error);
    bool reorderParts(const notation::INotationPtr& notation, QString& error);
    mu::engraving::Part* addPart(const notation::INotationPtr& notation, const QString& museScoreInstrumentId, QString& error,
                                 const QString& staffName = QString());
    void nameStaff(const notation::INotationPtr& notation, mu::engraving::Part* part, const QString& staffName);
    bool replaceRegion(const notation::INotationPtr& notation, mu::engraving::Part* part, int firstIdx, int lastIdx,
                       const QByteArray& musicXml, QString& error);
    void removeProposalColor(const notation::INotationPtr& notation);

    // aprendizado: o que a proposta escreveu e o compositor aceitou, para exportar a mesma região depois
    struct LearningRecord {
        QString proposalId;
        QString workId;
        notation::INotationWeakPtr notation;
        std::vector<quint64> partIds;   // identificadores das pautas escritas, na ordem das operações
        int firstIdx = 0;               // posições do primeiro e do último compasso escritos
        int lastIdx = -1;
        int measureCount = 0;           // quantos compassos a partitura tinha quando a proposta foi aplicada
    };
    QJsonArray learningTokens(const notation::INotationPtr& notation, const LearningRecord& record) const;
    void learningAccepted();
    void finalizeLearning(bool consume = true);
    bool learningRegionIsValid(const notation::INotationPtr& notation, const LearningRecord& record) const;
    void watchProject();
    void learningNote(const QString& line);

    // backup automático: "dispara e esquece" (erro vai para o registro, nunca para uma janela)
    void scheduleBackup(const QString& reason);       // adia para depois do que está acontecendo agora
    void backupBeforeClosing();
    void finishBackup(bool ok, const QString& text, const std::weak_ptr<project::INotationProject>& project);
    void backupNote(const QString& line);

    // teste automático (só com a variável de ambiente ATELIER_AUTOTEST; ver fork/LEIA-ME.md)
    void startAutotest();
    void autotestBackupStep(const notation::INotationPtr& notation);
    void autotestStep();
    void autotestSelect(const notation::INotationPtr& notation);
    void autotestLog(const QString& line);
    void autotestChatStep(const notation::INotationPtr& notation);
    QString autotestSnapshot() const;

    // conversa com o cérebro (caderno, formações, instrumentos, gasto)
    using ApiCallback = std::function<void (int status, const QJsonDocument& json)>;
    void callApi(const QByteArray& verb, const QString& path, const QJsonDocument& body, ApiCallback done);
    static QString apiError(int status, const QJsonDocument& json);

    // obra e caderno
    void updateWork();
    void updateWorkSaved();
    void reloadNotebook();
    void setNotebookNotice(const QString& text);
    void noteNotebookWrite();

    // formação, instrumentos e gasto
    void loadInstruments();
    void loadSavedFormations();
    void refreshUsage();
    void setFormationNotice(const QString& text);
    void loadStoredFormation();
    void storeFormation() const;
    QString instrumentName(const QString& id) const;
    int defaultPerStaff(const QString& id) const;   // 0 = instrumento desconhecido (lista ainda não chegou)

    // aceitar automaticamente quando o compositor edita a partitura
    void watchNotation();
    void onUndoStackChanged();
    void forgetProposal();

    QNetworkAccessManager m_network;
    QTimer m_pollTimer;
    QString m_brainUrl;
    bool m_healthRequestRunning = false;
    QPointer<QNetworkReply> m_proposalReply;
    bool m_cancelRequested = false;

    bool m_connected = false;
    QString m_model;
    QString m_command;
    QString m_explanation;
    bool m_hasProposal = false;
    bool m_busy = false;

    // proposta pendente
    notation::INotationWeakPtr m_proposalNotation;
    size_t m_stateIndexAfterProposal = 0;
    bool m_applying = false;
    notation::INotationWeakPtr m_watchedNotation;
    bool m_helloRequest = false;                     // o pedido em andamento é o de teste da ponte (__hello__)
    LearningRecord m_pendingLearning;                // da proposta pendente
    std::vector<LearningRecord> m_acceptedLearning;  // aceitas e ainda sem versão final
    std::weak_ptr<project::INotationProject> m_watchedProject;

    // backup automático
    QTimer m_backupTimer;
    bool m_backupDirty = false;          // a obra mudou desde o último backup
    bool m_backupRunning = false;
    QString m_backupQueuedReason;        // pedido que chegou com outro backup em andamento
    QString m_lastBackupNote;
    int m_backupsDone = 0;               // só para o teste automático

    // obra e caderno
    QString m_workId;
    bool m_instrumentsLoading = false;
    bool m_usageLoading = false;
    bool m_workSaved = true;
    bool m_workIdUnpersisted = false;   // o id acabou de ser criado e ainda não está no arquivo da obra
    QString m_pendingCommand;           // pedido enviado e ainda sem resposta (aparece no chat)
    QString m_lastProposalId;
    QString m_lastExplanation;
    QVariantList m_messages;
    QVariantList m_decisions;
    QString m_notebookNotice;
    QString m_mode = QStringLiteral("orquestrar");

    // formação
    QVariantList m_instruments;
    QMap<QString, int> m_counts;
    QMap<QString, int> m_perStaff;   // só o que o compositor escolheu (1 ou 2); o resto vale o padrão do instrumento
    QVariantList m_savedFormations;
    QString m_formationNotice;
    QString m_monthSpend;

    // teste automático
    QTimer m_autotestTimer;
    int m_autotestStep = 0;
    int m_autotestWaitTicks = 0;
};
}
