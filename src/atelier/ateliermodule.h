/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include <memory>

#include "modularity/imodulesetup.h"

namespace mu::atelier {
class AtelierBackup;

class AtelierModule : public muse::modularity::IModuleSetup
{
public:
    std::string moduleName() const override;

    //! O backup automático nasce aqui, com o programa: continua funcionando com o painel do Atelier fechado.
    void registerExports() override;
    void onAllInited(const muse::IApplication::RunMode& mode) override;
    void onDeinit() override;

private:
    std::shared_ptr<AtelierBackup> m_backup;
};
}
