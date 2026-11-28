/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick

import Muse.Ui
import Muse.UiComponents

// Aba "Versões e Backups": as versões que o compositor guarda de um trecho e as cópias de segurança da obra.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 5000

    property int section: 0
    readonly property var sectionNames: [qsTrc("atelier", "Versões"), qsTrc("atelier", "Backups")]

    VersionsView {
        anchors.fill: parent
        visible: root.section === 0

        bridge: root.bridge
        navigationPanel: root.navigationPanel
        navigationRowStart: root.navigationRowStart + 1000
    }

    BackupsView {
        anchors.fill: parent
        visible: root.section === 1

        bridge: root.bridge
        navigationPanel: root.navigationPanel
        navigationRowStart: root.navigationRowStart
    }
}
