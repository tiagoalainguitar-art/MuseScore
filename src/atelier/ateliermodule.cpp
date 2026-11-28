/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#include "ateliermodule.h"

#include "atelierbackup.h"

using namespace mu::atelier;

std::string AtelierModule::moduleName() const
{
    return "atelier";
}

void AtelierModule::registerExports()
{
    m_backup = std::make_shared<AtelierBackup>(iocContext());
    ioc()->registerExport<IAtelierBackup>(moduleName(), m_backup);
}

void AtelierModule::onAllInited(const muse::IApplication::RunMode& mode)
{
    // Só no programa com janelas (o conversor de linha de comando não faz backup).
    if (mode == muse::IApplication::RunMode::GuiApp) {
        m_backup->init();
    }
}

void AtelierModule::onDeinit()
{
    m_backup->deinit();
}
