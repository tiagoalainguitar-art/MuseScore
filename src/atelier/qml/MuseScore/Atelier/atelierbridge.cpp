/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#include "atelierbridge.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

using namespace mu::atelier;

AtelierBridge::AtelierBridge(QObject* parent)
    : QObject(parent)
{
    // O cérebro só existe neste computador: nunca passar por proxy.
    m_network.setProxy(QNetworkProxy::NoProxy);

    m_brainUrl = qEnvironmentVariable("ATELIER_BRAIN_URL", QStringLiteral("http://127.0.0.1:8765"));

    m_pollTimer.setInterval(POLL_INTERVAL_MS);
    connect(&m_pollTimer, &QTimer::timeout, this, &AtelierBridge::refreshHealth);
    m_pollTimer.start();

    QTimer::singleShot(0, this, &AtelierBridge::refreshHealth);
}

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

void AtelierBridge::sendSelection()
{
    // O envio da seleção e a proposta colorida chegam na etapa seguinte (Tarefa 8).
    setExplanation(tr("O envio da seleção ainda não está pronto: chega na próxima etapa."));
}

void AtelierBridge::acceptProposal()
{
    // Tarefa 8.
}

void AtelierBridge::rejectProposal()
{
    // Tarefa 8.
}
