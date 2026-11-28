/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <QString>
#include <QStringList>

#include "async/notification.h"
#include "modularity/imoduleinterface.h"

namespace mu::atelier {
//! O backup automático da obra. Vive com o programa (módulo), não com o painel: continua com o painel fechado.
//! O painel só avisa quando uma proposta é aceita e pede "fazer backup agora".
class IAtelierBackup : MODULE_CONTEXT_INTERFACE
{
    INTERFACE_ID(IAtelierBackup)

public:
    virtual ~IAtelierBackup() = default;

    //! A identidade da obra aberta (`atelierId`, guardada dentro do arquivo). Cria uma na memória se a obra ainda não tem.
    virtual QString ensureWorkId() = 0;
    //! Quem usa o id para guardar algo fora do arquivo (backup, ideia, caderno) chama isto: se o id ainda só existe na memória,
    //! a obra é marcada como modificada, para o MuseScore oferecer salvar (é o arquivo que guarda o id). Salvar a obra também
    //! passa a valer. Sem isto, "Não salvar" deixava backups e ideias presos a um id que nunca mais existe.
    virtual void ensureWorkIdSaved() = 0;

    //! Pede um backup para daqui a pouco (nunca grava no meio de uma edição). `backupNow` grava já.
    virtual void requestBackup(const QString& reason) = 0;
    virtual void backupNow(const QString& reason) = 0;

    //! Mudanças feitas pelo próprio Atelier (aplicar ou rejeitar uma proposta) não contam como "a obra mudou".
    virtual void setIgnoreChanges(bool ignore) = 0;

    virtual bool backupRunning() const = 0;
    //! Os motivos que o último backup terminado cobria (pedidos que chegaram com outro em andamento entram no seguinte).
    virtual QStringList lastFinishedReasons() const = 0;
    virtual int backupsDone() const = 0;   // quantos deram certo desde que o programa abriu
    virtual QString lastFailure() const = 0;   // por que o último backup não foi feito, em português simples (vazio se deu certo)
    virtual muse::async::Notification backupsChanged() const = 0;   // um backup terminou (deu certo ou não)

    //! Só para o teste automático (ATELIER_AUTOTEST): confere que o backup segue vivo com o painel fechado.
    virtual void autotestWithoutPanel() = 0;
};
}
