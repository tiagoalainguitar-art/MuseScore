/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick

import Muse.Ui
import Muse.UiComponents

// Aba "Ideias": a caixa de ideias da obra e, na outra parte, o que liga o celular a ela.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 1000

    property int section: 0
    readonly property var sectionNames: [qsTrc("atelier", "Ideias"), qsTrc("atelier", "Celular")]

    // Só para o teste automático (ATELIER_AUTOTEST_SECAO): abre numa parte da aba
    Component.onCompleted: {
        if (root.bridge && root.bridge.testSection >= 0) {
            root.section = Math.min(root.bridge.testSection, root.sectionNames.length - 1)
        }
    }

    IdeasView {
        anchors.fill: parent
        visible: root.section === 0

        bridge: root.bridge
        navigationPanel: root.navigationPanel
        navigationRowStart: root.navigationRowStart
    }

    CelularView {
        anchors.fill: parent
        visible: root.section === 1

        bridge: root.bridge
        navigationPanel: root.navigationPanel
        navigationRowStart: root.navigationRowStart + 500
    }
}
