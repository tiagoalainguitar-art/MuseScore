/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// As opções que o cérebro devolveu (ponte, rearmonização, contraponto): o compositor escolhe uma e ela entra em vermelho.
ColumnLayout {
    id: root

    property var view: null
    property int nav: 0
    property var options: []

    signal apply(int index)

    Layout.fillWidth: true
    spacing: 6

    Repeater {
        model: root.options

        delegate: ColumnLayout {
            id: card

            required property var modelData
            required property int index

            Layout.fillWidth: true
            spacing: 4

            SeparatorLine {
                Layout.fillWidth: true
            }

            Lbl {
                text: qsTrc("atelier", "Opção %1: %2").arg(card.index + 1).arg(card.modelData.titulo)
                bold: true
            }

            Lbl {
                visible: card.modelData.explanation !== ""
                text: card.modelData.explanation
                maximumLineCount: 5
            }

            Lbl {
                visible: card.modelData.warnings && card.modelData.warnings.length > 0
                text: card.modelData.warnings ? "• " + card.modelData.warnings.slice(0, 3).join("\n• ") : ""
                dim: true
                maximumLineCount: 6
            }

            Btn {
                Layout.fillWidth: true

                text: qsTrc("atelier", "Usar a opção %1").arg(card.index + 1)
                accentButton: card.index === 0
                view: root.view
                nav: root.nav + card.index

                onClicked: root.apply(card.index)
            }
        }
    }
}
