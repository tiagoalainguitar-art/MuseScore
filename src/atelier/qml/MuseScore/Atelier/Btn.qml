/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick

import Muse.Ui
import Muse.UiComponents

// Botão das abas do Atelier: estreito (cabe em 220 px) e já ligado à navegação por teclado da aba (`view` é a aba).
FlatButton {
    id: root

    property var view: null
    property int nav: 0

    minWidth: 0

    navigation.panel: root.view ? root.view.navigationPanel : null
    navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0
}
