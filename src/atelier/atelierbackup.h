/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <functional>
#include <memory>

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include "actions/iactionsdispatcher.h"
#include "async/asyncable.h"
#include "modularity/ioc.h"
#include "ui/imainwindow.h"

#include "context/iglobalcontext.h"
#include "notation/inotation.h"
#include "project/inotationproject.h"

#include "iatelierbackup.h"

class QEvent;

namespace mu::atelier {
//! Backup automático da obra, com a vida do programa (criado pelo módulo), não a do painel:
//!  - a cada 10 minutos, se a obra mudou desde o último backup;
//!  - quando uma proposta é aceita (o painel avisa, `requestBackup`);
//!  - quando a janela principal ou a obra vai fechar.
//! Pede um caminho ao cérebro (POST /v1/backup/prepare), grava a obra com `writeToDevice` e confirma (POST /v1/backup/commit).
//! Nunca salva a obra do compositor nem a marca como salva. Tudo é "dispara e esquece": erro vai para
//! `%LOCALAPPDATA%\Atelier\logs\backup.log`, nunca para uma janela.
class AtelierBackup : public QObject, public IAtelierBackup, public muse::Contextable, public muse::async::Asyncable
{
    Q_OBJECT

    muse::ContextInject<context::IGlobalContext> globalContext = { this };
    muse::ContextInject<muse::actions::IActionsDispatcher> dispatcher = { this };
    muse::ContextInject<muse::ui::IMainWindow> mainWindow = { this };

public:
    explicit AtelierBackup(const muse::modularity::ContextPtr& iocCtx);
    ~AtelierBackup() override;

    void init();     // liga relógio, ganchos de fechar e a vigia da obra (só no programa com janelas)
    void deinit();   // desliga tudo antes de o programa se desmontar

    QString ensureWorkId() override;
    void ensureWorkIdSaved() override;
    void requestBackup(const QString& reason) override;
    void backupNow(const QString& reason) override;
    void setIgnoreChanges(bool ignore) override { m_ignoreChanges = ignore; }
    bool backupRunning() const override { return m_running; }
    QStringList lastFinishedReasons() const override { return m_lastFinishedReasons; }
    int backupsDone() const override { return m_done; }
    QString lastFailure() const override { return m_lastFailure; }
    muse::async::Notification backupsChanged() const override { return m_backupsChanged; }
    void autotestWithoutPanel() override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   // janela principal fechando: última chance de um backup

private:
    static constexpr int BACKUP_INTERVAL_MS = 10 * 60 * 1000;
    static constexpr int API_TIMEOUT_MS = 10000;

    using ApiCallback = std::function<void (int status, const QJsonDocument& json)>;
    void post(const QString& path, const QJsonObject& body, ApiCallback done);
    static QString apiError(int status, const QJsonDocument& json);

    void watchProject();
    void watchNotation();
    void startBackup(const QStringList& reasons);
    void backupBeforeClosing();
    void finish(bool ok, const QString& text, const std::weak_ptr<project::INotationProject>& project, const QString& userText = QString());
    void note(const QString& line);

    QNetworkAccessManager m_network;
    QString m_brainUrl;
    QTimer m_timer;
    bool m_started = false;
    bool m_dirty = false;            // a obra mudou desde o último backup
    bool m_running = false;
    bool m_ignoreChanges = false;
    QStringList m_queuedReasons;     // pedidos que chegaram com outro backup em andamento (o seguinte cobre todos)
    QStringList m_runningReasons;
    QStringList m_lastFinishedReasons;
    QString m_lastNote;
    QString m_lastFailure;
    int m_done = 0;
    QSet<QString> m_unpersistedIds;  // ids criados na memória que o arquivo da obra ainda não guarda
    std::weak_ptr<project::INotationProject> m_watchedProject;
    std::weak_ptr<notation::INotation> m_watchedNotation;
    muse::async::Notification m_backupsChanged;

    // teste automático
    QTimer m_testTimer;
    int m_testStep = 0;
    int m_testWait = 0;
    int m_testBaseline = 0;
};
}
