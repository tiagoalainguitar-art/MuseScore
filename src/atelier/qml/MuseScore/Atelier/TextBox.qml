/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
import QtQuick
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Campo de texto de uma linha das abas: `value` guarda o que foi escrito.
TextInputField {
    id: root

    property var view: null
    property int nav: 0
    property string value: ""

    Layout.fillWidth: true

    currentText: root.value
    clearTextButtonVisible: true

    navigation.panel: root.view ? root.view.navigationPanel : null
    navigation.row: root.view ? root.view.navigationRowStart + root.nav : 0

    onTextChanged: function(newTextValue) {
        root.value = newTextValue
    }
}
