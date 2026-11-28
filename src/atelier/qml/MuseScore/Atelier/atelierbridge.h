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
#include <QVariantMap>
#include <qqmlintegration.h>

#include "actions/iactionsdispatcher.h"
#include "async/asyncable.h"
#include "modularity/ioc.h"

#include "iatelierbackup.h"
#include "context/iglobalcontext.h"
#include "notation/iinstrumentsrepository.h"
#include "project/inotationproject.h"
#include "project/inotationwritersregister.h"
#include "project/iprojectcreator.h"
#include "project/iprojectfilescontroller.h"
#include "iinteractive.h"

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

    Q_PROPERTY(QVariantList ideas READ ideas NOTIFY ideasChanged)
    Q_PROPERTY(QString ideasNotice READ ideasNotice NOTIFY ideasNoticeChanged)
    Q_PROPERTY(QString ideasStatus READ ideasStatus NOTIFY ideasStatusChanged)
    Q_PROPERTY(QString ideasFolder READ ideasFolder NOTIFY foldersChanged)
    Q_PROPERTY(QString cloudFolder READ cloudFolder NOTIFY foldersChanged)
    Q_PROPERTY(QVariantList backups READ backups NOTIFY backupsChanged)
    Q_PROPERTY(QString backupsNotice READ backupsNotice NOTIFY backupsNoticeChanged)
    Q_PROPERTY(QString backupsStatus READ backupsStatus NOTIFY backupsStatusChanged)
    Q_PROPERTY(bool backupBusy READ backupBusy NOTIFY backupBusyChanged)
    Q_PROPERTY(QString backupsInfo READ backupsInfo NOTIFY backupsInfoChanged)
    Q_PROPERTY(QString restoredNote READ restoredNote NOTIFY restoredNoteChanged)

    // celular (Ideias > Celular): o servidor do celular, a rede de casa e a obra que o celular mostra
    Q_PROPERTY(bool celularRedeLocal READ celularRedeLocal NOTIFY celularChanged)
    Q_PROPERTY(bool celularServidorLigado READ celularServidorLigado NOTIFY celularChanged)
    Q_PROPERTY(QString celularServidor READ celularServidor NOTIFY celularChanged)   // "ligado (porta 8766)", "desligado"...
    Q_PROPERTY(QString celularObra READ celularObra NOTIFY celularChanged)           // a obra aberta aparece (ou não) no celular
    Q_PROPERTY(QString celularNotice READ celularNotice NOTIFY celularChanged)       // aviso (cérebro antigo, erro)
    Q_PROPERTY(QString celularStatus READ celularStatus NOTIFY celularChanged)       // o que a última ação fez

    // ferramentas das abas Compor, Biblioteca, Voz e Reaper
    Q_PROPERTY(QString selectionInfo READ selectionInfo NOTIFY selectionInfoChanged)   // "Compassos 3 a 6 · Violino" (vazio: nada selecionado)
    Q_PROPERTY(QVariantList partItems READ partItems NOTIFY selectionInfoChanged)       // as pautas da obra: token, name
    Q_PROPERTY(bool toolBusy READ toolBusy NOTIFY toolBusyChanged)
    Q_PROPERTY(bool workBusy READ workBusy NOTIFY workBusyChanged)           // o chat OU uma ferramenta está esperando o cérebro
    Q_PROPERTY(QString workLabel READ workLabel NOTIFY workBusyChanged)
    Q_PROPERTY(QString toolLabel READ toolLabel NOTIFY toolBusyChanged)
    Q_PROPERTY(int toolSeconds READ toolSeconds NOTIFY toolSecondsChanged)
    Q_PROPERTY(QVariantMap marks READ marks NOTIFY marksChanged)
    Q_PROPERTY(QVariantMap libraryJob READ libraryJob NOTIFY libraryJobChanged)
    Q_PROPERTY(QString libraryFolder READ libraryFolder NOTIFY foldersChanged)
    Q_PROPERTY(QString profile READ profile NOTIFY profileChanged)

    // ditado (cérebro: /v1/dictation/*): o estado do modelo (instalado, baixando, porcentagem, idioma...)
    Q_PROPERTY(QVariantMap dictation READ dictation NOTIFY dictationChanged)

    // gravar pelo cérebro (área Gravar e o microfone da Conversa) e ouvir pelo cérebro (o MuseScore daqui não toca áudio sozinho)
    Q_PROPERTY(QVariantMap recorder READ recorder NOTIFY recorderChanged)   // GET /v1/voz2/gravacao/estado (estado, segundos, nivel, finalidade...)
    Q_PROPERTY(QVariantMap player READ player NOTIFY playerChanged)         // GET /v1/voz2/reproducao/estado (tocando, id, segundos, duracao)
    Q_PROPERTY(QString dictationOwner READ dictationOwner NOTIFY recorderChanged)   // o campo que recebe o texto do ditado gravado
    Q_PROPERTY(bool dictationStopping READ dictationStopping NOTIFY recorderChanged)   // parou e o Whisper está escrevendo
    Q_PROPERTY(bool workCancellable READ workCancellable NOTIFY workBusyChanged)    // o "Cancelar" da faixa Processando faz algo

    // só para o teste automático: ATELIER_AUTOTEST_ABA (aba aberta ao ligar) e ATELIER_AUTOTEST_LARGURA (painel mais estreito)
    Q_PROPERTY(int testTab READ testTab CONSTANT)
    Q_PROPERTY(int testWidth READ testWidth CONSTANT)
    Q_PROPERTY(int testSection READ testSection CONSTANT)
    Q_PROPERTY(bool testQml READ testQml CONSTANT)
    Q_PROPERTY(bool testMenu READ testMenu CONSTANT)

    QML_ELEMENT

    muse::ContextInject<context::IGlobalContext> globalContext = { this };
    muse::ContextInject<notation::IInstrumentsRepository> instrumentsRepository = { this };
    muse::ContextInject<project::INotationWritersRegister> writers = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };
    muse::ContextInject<IAtelierBackup> backup = { this };
    muse::ContextInject<project::IProjectFilesController> projectFiles = { this };
    muse::ContextInject<muse::IInteractive> interactive = { this };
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
    QVariantList ideas() const { return m_ideas; }
    QString ideasNotice() const { return m_ideasNotice; }
    QString ideasStatus() const { return m_ideasStatus; }
    QString ideasFolder() const { return m_ideasFolder; }
    QString cloudFolder() const { return m_cloudFolder; }
    QVariantList backups() const { return m_backups; }
    QString backupsNotice() const { return m_backupsNotice; }
    QString backupsStatus() const { return m_backupsStatus; }
    bool backupBusy() const { return m_backupBusy; }
    QString backupsInfo() const { return m_backupsInfo; }
    QString restoredNote() const { return m_restoredNote; }
    bool celularRedeLocal() const { return m_celularRede; }
    bool celularServidorLigado() const { return m_celularServerOn; }
    QString celularServidor() const;
    QString celularObra() const;
    QString celularNotice() const;
    QString celularStatus() const { return m_celularStatus; }
    int testTab() const { return qEnvironmentVariableIsSet("ATELIER_AUTOTEST_ABA") ? qEnvironmentVariableIntValue("ATELIER_AUTOTEST_ABA") : -1; }
    int testWidth() const { return qEnvironmentVariableIntValue("ATELIER_AUTOTEST_LARGURA"); }
    bool testMenu() const { return qEnvironmentVariableIsSet("ATELIER_AUTOTEST_MENU"); }   // só para a captura de tela: abre a lista de abas
    bool testQml() const { return qEnvironmentVariable("ATELIER_AUTOTEST_MODE") == QLatin1String("qml") && qEnvironmentVariableIsSet("ATELIER_AUTOTEST"); }
    int testSection() const { return qEnvironmentVariableIsSet("ATELIER_AUTOTEST_SECAO") ? qEnvironmentVariableIntValue("ATELIER_AUTOTEST_SECAO") : -1; }
    QString selectionInfo() const { return m_selectionInfo; }
    QVariantList partItems() const { return m_partItems; }
    bool toolBusy() const { return m_toolBusy; }
    bool workBusy() const { return m_busy || m_toolBusy || m_toolReply || m_jobWatching; }
    void syncWorkBusy();   // emite workBusyChanged se o estado "ocupado" (chat, ferramenta ou tarefa) mudou desde a última vez
    QString workLabel() const { return m_busy ? tr("Pedido do chat") : m_toolLabel; }
    QString toolLabel() const { return m_toolLabel; }
    int toolSeconds() const { return m_toolSeconds; }
    QVariantMap marks() const { return m_marks; }
    QVariantMap libraryJob() const { return m_libraryJob; }
    QString libraryFolder() const { return m_libraryFolder; }
    QString profile() const { return m_profile; }
    QVariantMap dictation() const { return m_dictation; }
    QVariantMap recorder() const { return m_recorder; }
    QVariantMap player() const { return m_player; }
    QString dictationOwner() const { return m_dictationOwner; }
    bool dictationStopping() const { return m_dictationStopping; }
    bool workCancellable() const { return m_busy || m_toolReply || m_jobWatching; }

    Q_INVOKABLE void refreshHealth();
    Q_INVOKABLE void sendSelection();
    Q_INVOKABLE void cancelRequest();
    Q_INVOKABLE void acceptProposal();
    Q_INVOKABLE void rejectProposal();
    Q_INVOKABLE void flushLearning();   // o painel foi escondido: manda uma versão final provisória (não fecha a proposta)
    Q_INVOKABLE void backupNow(const QString& reason);   // pede ao serviço de backup (que vive com o programa) uma cópia da obra, sem salvá-la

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

    // ideias (pasta escolhida pelo compositor; o cérebro lê e grava)
    Q_INVOKABLE void refreshIdeas();
    Q_INVOKABLE void createIdea(const QString& text);
    Q_INVOKABLE void archiveIdea(const QString& id);
    Q_INVOKABLE void sendIdeaToChat(const QString& id);   // põe o texto da ideia na caixa de pedido do chat

    // backups
    Q_INVOKABLE void refreshBackups();
    Q_INVOKABLE void backupFromPanel();                    // "Fazer backup agora"
    Q_INVOKABLE void restoreBackup(const QString& id);     // cria a cópia restaurada e a abre em outra janela

    // celular (cérebro: /v1/celular-admin/*; o servidor do celular é outro programa, aberto por iniciar-celular.cmd)
    Q_INVOKABLE void refreshCelular();                    // estado do pareamento, da rede de casa e do servidor do celular
    Q_INVOKABLE void watchCelular(bool on);               // a tela do celular está à vista: confere o servidor a cada 5 s
    Q_INVOKABLE void openCelularPairing();                // abre a página de pareamento do cérebro no navegador
    Q_INVOKABLE void setCelularRedeLocal(bool on);        // "Usar a rede de casa"

    // pastas (cérebro: /v1/config)
    Q_INVOKABLE void chooseCloudFolder();
    Q_INVOKABLE void chooseIdeasFolder();
    Q_INVOKABLE void setCloudFolder(const QString& path);   // texto vazio tira a pasta
    Q_INVOKABLE void setIdeasFolder(const QString& path);

    // ferramentas: um pedido ao cérebro com a seleção e o contexto da partitura (ver atelierbridge_ferramentas.cpp).
    //  options: busy (mostra "processando" e deixa cancelar), label, timeout (ms), selection ("range", "all", "transition",
    //  "none"), selectionField, musicxml (manda só a partitura inteira no campo "musicxml"), context, formation,
    //  apply ("proposal": aplica em vermelho se a resposta trouxer "operations"), allParts (os compassos selecionados em
    //  todas as pautas).
    Q_INVOKABLE void callTool(const QString& key, const QString& verb, const QString& path, const QVariantMap& body,
                              const QVariantMap& options = QVariantMap());
    Q_INVOKABLE void cancelTool();
    Q_INVOKABLE void cancelWork();
    // a última aba e a última parte de cada aba (lembradas entre uma sessão e outra; o teste automático não grava nada)
    Q_INVOKABLE int savedTab() const;
    Q_INVOKABLE int savedSection(int tab) const;
    Q_INVOKABLE void saveNav(int tab, int section);   // cancela o que estiver esperando: o pedido do chat ou a ferramenta
    Q_INVOKABLE bool applyOption(const QVariantMap& proposal);   // aplica uma das opções que o cérebro devolveu
    Q_INVOKABLE void markTransition(const QString& which);       // "a" ou "b": a seleção vira o fim de A ou o começo de B
    Q_INVOKABLE void clearMarks();
    Q_INVOKABLE QString selectionText() const;                   // "Compassos 3 a 6 · Violino, Viola" (vazio: nada selecionado)
    Q_INVOKABLE QVariantMap targetPart() const;                  // a primeira pauta selecionada: token, name, instrument, staves
    Q_INVOKABLE QString chooseFile(const QString& title, const QStringList& extensions);
    Q_INVOKABLE QString chooseFolder(const QString& title);
    Q_INVOKABLE void openFolder(const QString& path);   // mostra o arquivo (ou a pasta) no Explorer do Windows
    Q_INVOKABLE void chooseLibraryFolder();
    Q_INVOKABLE void setLibraryFolder(const QString& path);
    Q_INVOKABLE void startJob(const QString& path, const QVariantMap& body);   // indexar a biblioteca ou gerar guias, acompanhando o andamento
    Q_INVOKABLE void setProfile(const QString& id);
    Q_INVOKABLE QString workTitle() const;
    Q_INVOKABLE QVariantList partList() const;                                   // as pautas da obra: token, name
    Q_INVOKABLE void sendCommandToChat(const QString& text, const QString& mode);   // põe o pedido na caixa do chat e mostra a aba Chat
    Q_INVOKABLE void autotestNote(const QString& line);
    Q_INVOKABLE QString autotestEnv(const QString& name) const;                  // só para o teste automático: uma variável de ambiente                          // só para o teste automático: uma linha no log
    Q_INVOKABLE void showTab(int index);                                         // pede ao painel para mostrar uma aba
    Q_INVOKABLE void showTransition();                                           // mostra Compor, na parte "Ligar" (A e B já marcados)
    Q_INVOKABLE void selectMeasuresByNumber(int firstNumber, int lastNumber);    // seleciona os compassos (número impresso) em todas as pautas
    Q_INVOKABLE QStringList chooseFiles(const QString& title, const QStringList& extensions);   // um ou mais arquivos
    Q_INVOKABLE void copyToClipboard(const QString& text);
    Q_INVOKABLE void autotestSelectStaff(int staff, int firstIdx, int lastIdx);   // só para o teste da tela: compassos de uma pauta só

    // ditado (ver atelierbridge_onda.cpp): o modelo é baixado só quando o compositor aperta o botão
    Q_INVOKABLE void refreshDictation();
    Q_INVOKABLE void downloadDictation();
    Q_INVOKABLE void cancelDictationDownload();
    Q_INVOKABLE void setDictationLanguage(const QString& language);   // "pt", "en" ou "auto"

    // gravar e ouvir (ver atelierbridge_gravar.cpp). kind: "tomada" (área Gravar) ou "ditado" (o microfone da Conversa).
    //  O estado é consultado a cada 150 ms pelo relógio do C++ enquanto grava (e a cada 400 ms enquanto toca).
    Q_INVOKABLE void startRecording(const QString& kind, const QVariantMap& body);   // responde em toolFinished("recordStart")
    Q_INVOKABLE void stopRecording();                                                // a tomada: toolFinished("recordStop", ok, {take})
    Q_INVOKABLE void cancelRecording();   // a gravação em andamento (tomada ou ditado, pela rota de cada um)
    Q_INVOKABLE void refreshRecorder();
    Q_INVOKABLE void checkRecorderOnOpen();   // ao abrir o painel: há uma gravação (de ditado) do cérebro em andamento?
    // Para o ditado e escreve o texto (o campo que começou, ou a Conversa). Nunca é barrado por outra ação em andamento.
    Q_INVOKABLE void stopDictation();
    Q_INVOKABLE void playAudio(const QVariantMap& body);                             // {take_id} ou {idea_id}: toolFinished("play")
    Q_INVOKABLE void stopAudio();
    Q_INVOKABLE QVariantMap scoreDefaults() const;   // compasso, andamento (semínimas) e tom no ponto de inserção (seleção ou compasso 1)

    // big band: a formação pronta (vira a formação escolhida e uma formação salva) e a partitura nova, aberta no MuseScore
    Q_INVOKABLE void useBigbandFormation();
    Q_INVOKABLE QString bigbandFormationName() const;   // "Big band", ou "Big band (2)" se já existe uma com esse nome (nunca sobrescreve)
    Q_INVOKABLE void newBigbandScore(const QVariantMap& body);

signals:
    void dictationChanged();
    void recorderChanged();
    void playerChanged();
    void proposalAccepted();   // a proposta pendente foi aceita (Aceitar, edição da partitura ou um pedido novo)
    void toolBusyChanged();
    void selectionInfoChanged();
    void workBusyChanged();
    void toolSecondsChanged();
    void toolFinished(const QString& key, bool ok, const QVariant& data, const QString& message);
    void marksChanged();
    void libraryJobChanged();
    void profileChanged();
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
    void ideasChanged();
    void ideasNoticeChanged();
    void ideasStatusChanged();
    void foldersChanged();
    void backupsChanged();
    void backupsNoticeChanged();
    void backupsStatusChanged();
    void backupBusyChanged();
    void backupsInfoChanged();
    void restoredNoteChanged();
    void celularChanged();
    void ideaCreated();      // a ideia foi guardada (a tela pode limpar o campo)
    void ideaSentToChat();   // o painel pode mostrar a aba Chat
    void menuRequested();           // só para a captura de tela: abre a lista de abas
    void tabRequested(int index);   // o painel mostra essa aba (posição no StackLayout)
    void transitionRequested();     // a aba Compor mostra a parte "Ligar"
    void qmlTestTick();             // só para o teste automático "qml": o roteiro do painel dá mais um passo

private:
    static constexpr int POLL_INTERVAL_MS = 5000;
    static constexpr int HEALTH_TIMEOUT_MS = 3000;
    static constexpr int PROPOSAL_TIMEOUT_MS = 200000;   // pedido de proposta (a IA pode levar alguns minutos)
    static constexpr int TOOL_TIMEOUT_MS = 200000;       // ações longas das abas (ponte, contraponto, foto, guia...)
    static constexpr int MAX_JOB_FAILURES = 10;           // consultas seguidas sem resposta antes de parar de acompanhar uma tarefa
    static constexpr int MAX_INSERTED_MEASURES = 16;     // insert_measures: no máximo isto por proposta
    static constexpr int API_TIMEOUT_MS = 10000;
    static constexpr int MAX_INSTRUMENT_COUNT = 8;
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
    bool presentProposal(const notation::INotationPtr& notation, const QJsonObject& proposal);   // aplica em vermelho e mostra o texto

    // Como a partitura estava quando o pedido saiu: se mudou até a resposta chegar, a resposta não vale (ela fala em
    // posições de compasso e em fichas "pN" de antes).
    struct Stamp {
        bool valid = false;
        int measures = 0;
        std::vector<quint64> parts;   // identificadores das pautas, na ordem
        size_t undo = 0;              // índice da pilha de desfazer
    };
    Stamp takeStamp(const notation::INotationPtr& notation) const;
    bool stampMatches(const notation::INotationPtr& notation, const Stamp& stamp) const;
    static QString staleMessage();

    // seleção e contexto que vão ao cérebro
    struct SelectionInfo {
        int firstIdx = -1;               // posições (0 = primeiro compasso) do primeiro e do último compasso
        int lastIdx = -1;
        QJsonArray tokens;               // fichas "pN" das pautas selecionadas
        QString timeSignature;           // fórmula de compasso do primeiro compasso
        QStringList partNames;
        int measureCount = 0;
    };
    bool readSelection(const notation::INotationPtr& notation, bool allIfNone, SelectionInfo& info, QString& error) const;
    QJsonObject selectionJson(const notation::INotationPtr& notation, const SelectionInfo& info, QString& error) const;
    QJsonObject contextJson(const notation::INotationPtr& notation, const SelectionInfo* info, bool withFormation) const;
    QJsonArray formationJson() const;

    // aplicação da proposta
    bool applyProposal(const notation::INotationPtr& notation, const QJsonObject& proposal, QString& error);
    bool reorderParts(const notation::INotationPtr& notation, QString& error);
    mu::engraving::Part* addPart(const notation::INotationPtr& notation, const QString& museScoreInstrumentId, QString& error,
                                 const QString& staffName = QString());
    void nameStaff(const notation::INotationPtr& notation, mu::engraving::Part* part, const QString& staffName);
    bool replaceRegion(const notation::INotationPtr& notation, mu::engraving::Part* part, int firstIdx, int lastIdx,
                       const QByteArray& musicXml, QString& error);
    bool insertMeasures(const notation::INotationPtr& notation, const QJsonObject& op, QString& error);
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

    // celular
    void registerCelularWork();                           // a obra aberta (id e título) entra na lista de obras do celular
    void probeCelularServer(int port, bool https);
    void setCelularStatus(const QString& text);
    void autotestCelularStep(const notation::INotationPtr& notation);

    // ideias, backups e pastas
    void loadConfig();
    void putFolder(const QString& key, const QString& path);
    void setIdeasStatus(const QString& text);
    void setBackupsStatus(const QString& text);
    void setApplying(bool applying);   // mudanças do próprio Atelier não contam como "a obra mudou" para o backup
    QString restoreDirectory() const;
    void onBackupFinished();

    // ferramentas
    void finishTool(const QString& key, bool ok, const QVariant& data, const QString& message);
    void onToolReply(QNetworkReply* reply, const QString& key, const QString& applyMode, bool busy, int timeoutMs,
                     const notation::INotationWeakPtr& notation, const Stamp& stamp);
    void setToolBusy(bool busy, const QString& label = QString());
    void pollLibraryJob();
    void setLibraryJob(const QVariantMap& job);
    bool transitionIsValid(const notation::INotationPtr& notation, QString& error) const;
    QJsonObject transitionSelection(const notation::INotationPtr& notation, QString& error) const;

    // ditado e big band (atelierbridge_onda.cpp)
    void setDictation(const QVariantMap& state);
    void pollDictation();
    void setRecorder(const QVariantMap& state);
    void pollRecorder();
    void setPlayer(const QVariantMap& state);
    void pollPlayer();
    void claimNewBigbandScore();   // a partitura nova de big band que este Atelier criou: o tipo da obra vira Big band

    // teste automático (só com a variável de ambiente ATELIER_AUTOTEST; ver fork/LEIA-ME.md)
    void startAutotest();
    void autotestOndaStep(const notation::INotationPtr& notation);   // modos ditado e bigband (atelierbridge_onda_testes.cpp)
    void autotestFerramentasStep(const notation::INotationPtr& notation);
    void autotestBackupStep(const notation::INotationPtr& notation);
    void autotestAbasStep(const notation::INotationPtr& notation);
    void autotestSemIdStep(const notation::INotationPtr& notation);
    void autotestStep();
    void autotestSelect(const notation::INotationPtr& notation);
    void autotestLog(const QString& line);
    void autotestChatStep(const notation::INotationPtr& notation);
    QString autotestSnapshot() const;

    // conversa com o cérebro (caderno, formações, instrumentos, gasto)
    using ApiCallback = std::function<void (int status, const QJsonDocument& json)>;
    void callApi(const QByteArray& verb, const QString& path, const QJsonDocument& body, ApiCallback done, int timeoutMs = API_TIMEOUT_MS);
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

    // ideias, backups e pastas
    QVariantList m_ideas;
    QString m_ideasNotice;
    QString m_ideasStatus;
    QString m_ideasFolder;
    QString m_cloudFolder;
    QVariantList m_backups;
    QString m_backupsNotice;
    QString m_backupsStatus;
    bool m_backupBusy = false;           // "Fazer backup agora" em andamento
    QString m_backupsInfo;               // nota neutra da aba Backups (cópias de uma sessão anterior)
    QString m_restoredNote;              // a obra aberta é uma cópia restaurada
    QString m_restoredPath;              // a última cópia restaurada (só para o teste automático)

    // celular
    bool m_celularRede = false;          // o ajuste rede_local do cérebro
    bool m_celularServerOn = false;      // o servidor do celular responde na porta anotada
    bool m_celularServerKnown = false;   // já conferido (senão: "conferindo...")
    int m_celularPort = 0;
    QString m_celularNotice;
    QString m_celularRegisterNotice;     // o cérebro não sabe registrar uma obra só (versão antiga): fica avisado, sem tentar de novo
    bool m_celularRegisterUnsupported = false;
    QString m_celularUpsertPath = QStringLiteral("/v1/celular-admin/obras/");   // + id da obra (só o teste automático muda)
    QString m_celularStatus;
    QString m_celularRegistered;         // id e título (separados por quebra de linha) da última obra registrada com sucesso; vazio: nenhuma
    QString m_celularRegisteredTitle;
    bool m_celularRegistering = false;
    bool m_celularRegisterAgain = false;
    QTimer m_celularTimer;

    // obra e caderno
    QString m_workId;
    bool m_instrumentsLoading = false;
    bool m_usageLoading = false;
    bool m_workSaved = true;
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

    // ferramentas
    QPointer<QNetworkReply> m_toolReply;     // a ação longa em andamento (só uma por vez)
    bool m_toolBusy = false;
    bool m_workBusyShown = false;            // o último valor de workBusy() que o QML recebeu
    bool m_toolCancelled = false;
    QString m_toolLabel;
    int m_toolSeconds = 0;
    QTimer m_toolTimer;
    QTimer m_selectionTimer;                 // atualiza "Selecionado: ..." e a lista de pautas (relógio do C++, não do QML)
    QString m_selectionInfo;
    QVariantList m_partItems;
    QVariantMap m_marks;                     // {a: {start, end, text}, b: {...}} (posições) e measureCount
    Stamp m_optionsStamp;                    // a partitura quando saiu o último pedido de opções (ligar, rearmonizar, contraponto)
    Stamp m_requestStamp;                    // a partitura quando saiu o pedido do chat
    bool m_jobPollPending = false;           // uma consulta da tarefa ainda não voltou
    int m_jobFailures = 0;                   // consultas seguidas sem resposta
    QVariantMap m_libraryJob;
    QTimer m_jobTimer;
    bool m_jobWatching = false;
    QString m_libraryFolder;
    QString m_profile;

    // ditado
    QVariantMap m_dictation;
    QTimer m_dictationTimer;                 // consulta o andamento do download a cada segundo
    bool m_dictationPollPending = false;
    int m_dictationFailures = 0;             // consultas seguidas sem resposta (para de esperar depois de MAX_JOB_FAILURES)
    bool m_claimingBigband = false;          // o tipo Big band da partitura nova está sendo gravado (o aviso só sai se der certo)

    // gravar e ouvir
    QVariantMap m_recorder;
    QTimer m_recorderTimer;
    bool m_recorderPollPending = false;
    int m_recorderFailures = 0;
    QString m_dictationOwner;                // a chave do campo que começou o ditado (vazio: nenhum ditado desta ponte)
    bool m_dictationStopping = false;
    QVariantMap m_player;
    QTimer m_playerTimer;
    bool m_playerPollPending = false;

    // teste automático
    QTimer m_autotestTimer;
    int m_autotestStep = 0;
    int m_autotestWaitTicks = 0;
    bool m_autotestToolDone = false;         // modos das ferramentas: a última chamada terminou
    bool m_autotestToolOk = false;
    QString m_autotestToolKey;
    QString m_autotestToolMessage;
    QVariant m_autotestToolData;
    QVariantMap m_autotestMemo;              // o que um passo guarda para os seguintes
};
}
