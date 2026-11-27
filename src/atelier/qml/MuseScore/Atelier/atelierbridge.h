/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QNetworkAccessManager>
#include <qqmlintegration.h>

class QNetworkReply;

namespace mu::atelier {
//! Ponte entre o painel do Atelier e o cérebro (servidor local em 127.0.0.1:8765).
//! Nesta etapa: indicador de conexão (GET /health a cada 5 s). O envio de propostas vem na etapa seguinte.
class AtelierBridge : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool connected READ connected NOTIFY connectedChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY connectedChanged)
    Q_PROPERTY(QString command READ command WRITE setCommand NOTIFY commandChanged)
    Q_PROPERTY(QString explanation READ explanation NOTIFY explanationChanged)
    Q_PROPERTY(bool hasProposal READ hasProposal NOTIFY hasProposalChanged)

    QML_ELEMENT

public:
    explicit AtelierBridge(QObject* parent = nullptr);

    bool connected() const { return m_connected; }
    QString statusText() const;
    QString command() const { return m_command; }
    void setCommand(const QString& command);
    QString explanation() const { return m_explanation; }
    bool hasProposal() const { return m_hasProposal; }

    Q_INVOKABLE void refreshHealth();
    Q_INVOKABLE void sendSelection();
    Q_INVOKABLE void acceptProposal();
    Q_INVOKABLE void rejectProposal();

signals:
    void connectedChanged();
    void commandChanged();
    void explanationChanged();
    void hasProposalChanged();

private:
    void setConnected(bool connected, const QString& model = QString());
    void setExplanation(const QString& text);
    void onHealthFinished(QNetworkReply* reply);

    static constexpr int POLL_INTERVAL_MS = 5000;
    static constexpr int HEALTH_TIMEOUT_MS = 3000;

    QNetworkAccessManager m_network;
    QTimer m_pollTimer;
    QString m_brainUrl;
    bool m_healthRequestRunning = false;

    bool m_connected = false;
    QString m_model;
    QString m_command;
    QString m_explanation;
    bool m_hasProposal = false;
};
}
