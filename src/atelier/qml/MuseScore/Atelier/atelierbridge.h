/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <memory>

#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <qqmlintegration.h>

#include "async/asyncable.h"
#include "modularity/ioc.h"

#include "context/iglobalcontext.h"
#include "notation/iinstrumentsrepository.h"
#include "project/inotationwritersregister.h"
#include "project/iprojectcreator.h"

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
//!  - Aceitar tira a cor, Rejeitar desfaz tudo.
class AtelierBridge : public QObject, public muse::Contextable, public muse::async::Asyncable
{
    Q_OBJECT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY connectedChanged)
    Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY commandChanged)
    Q_PROPERTY(QString explanation READ explanation NOTIFY explanationChanged)
    Q_PROPERTY(bool hasProposal READ hasProposal NOTIFY hasProposalChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)

    QML_ELEMENT

    muse::ContextInject<context::IGlobalContext> globalContext = { this };
    muse::ContextInject<notation::IInstrumentsRepository> instrumentsRepository = { this };
    muse::ContextInject<project::INotationWritersRegister> writers = { this };
    muse::GlobalInject<project::IProjectCreator> projectCreator;

public:
    explicit AtelierBridge(QObject* parent = nullptr);

    bool connected() const { return m_connected; }
    QString statusText() const;
    QString command() const { return m_command; }
    void setCommand(const QString& command);
    QString explanation() const { return m_explanation; }
    bool hasProposal() const { return m_hasProposal; }
    bool busy() const { return m_busy; }

    Q_INVOKABLE void refreshHealth();
    Q_INVOKABLE void sendSelection();
    Q_INVOKABLE void cancelRequest();
    Q_INVOKABLE void acceptProposal();
    Q_INVOKABLE void rejectProposal();

signals:
    void connectedChanged();
    void commandChanged();
    void explanationChanged();
    void hasProposalChanged();
    void busyChanged();

private:
    static constexpr int POLL_INTERVAL_MS = 5000;
    static constexpr int HEALTH_TIMEOUT_MS = 3000;
    static constexpr int PROPOSAL_TIMEOUT_MS = 90000;

    void setConnected(bool connected, const QString& model = QString());
    void setExplanation(const QString& text);
    void setBusy(bool busy);
    void setHasProposal(bool has);
    void onHealthFinished(QNetworkReply* reply);

    // envio
    QJsonObject buildRequest(const notation::INotationPtr& notation, QString& error) const;
    void onProposalFinished(QNetworkReply* reply);

    // aplicação da proposta
    bool applyProposal(const notation::INotationPtr& notation, const QJsonObject& proposal, QString& error);
    mu::engraving::Part* addPart(const notation::INotationPtr& notation, const QString& museScoreInstrumentId, QString& error);
    bool replaceRegion(const notation::INotationPtr& notation, mu::engraving::Part* part, int firstNumber, int lastNumber,
                       const QByteArray& musicXml, QString& error);
    void removeProposalColor(const notation::INotationPtr& notation);

    // teste automático (só com a variável de ambiente ATELIER_AUTOTEST; ver fork/LEIA-ME.md)
    void startAutotest();
    void autotestStep();
    void autotestSelect(const notation::INotationPtr& notation);
    void autotestLog(const QString& line);
    QString autotestSnapshot() const;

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

    // teste automático
    QTimer m_autotestTimer;
    int m_autotestStep = 0;
    int m_autotestWaitTicks = 0;
};
}
