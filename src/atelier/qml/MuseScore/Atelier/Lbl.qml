/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Texto das abas: alinhado à esquerda, com quebra de linha. `bold` para títulos, `dim` para explicações.
StyledTextLabel {
    id: root

    property bool bold: false
    property bool dim: false

    Layout.fillWidth: true

    font: root.bold ? ui.theme.bodyBoldFont : ui.theme.bodyFont
    horizontalAlignment: Text.AlignLeft
    wrapMode: Text.WordWrap
    maximumLineCount: 12
    opacity: root.dim ? 0.7 : 1
}
