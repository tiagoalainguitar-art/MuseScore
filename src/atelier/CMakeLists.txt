# SPDX-License-Identifier: GPL-3.0-only
#
# Atelier: assistente de composição orquestral dentro do MuseScore.
# Todo o código novo do Atelier fica nesta pasta. O núcleo de notação do MuseScore não é modificado.

muse_create_module(atelier)

target_sources(atelier PRIVATE
    ateliermodule.cpp
    ateliermodule.h
    atelierbackup.cpp
    atelierbackup.h
    iatelierbackup.h
)

target_link_libraries(atelier PRIVATE Qt::Network)

add_subdirectory(qml/MuseScore/Atelier)
