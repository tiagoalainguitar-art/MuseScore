/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
#pragma once

#include "modularity/imodulesetup.h"

namespace mu::atelier {
class AtelierModule : public muse::modularity::IModuleSetup
{
public:
    std::string moduleName() const override;
};
}
