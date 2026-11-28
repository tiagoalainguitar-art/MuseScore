/*
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Atelier: assistente de composição orquestral dentro do MuseScore.
 */
pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import Muse.Ui
import Muse.UiComponents

// Aba "Formação": quantos de cada instrumento o Atelier deve escrever ao orquestrar.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 20

    property string formationName: ""
    readonly property alias bigbandBox: bigbandBox   // só para o teste da tela

    function savedModel() {
        const list = []
        const saved = root.bridge ? root.bridge.savedFormations : []
        for (let i = 0; i < saved.length; ++i) {
            list.push({ text: saved[i].name, value: saved[i].name })
        }
        return list
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: 8

        StyledTextLabel {
            Layout.fillWidth: true

            text: root.bridge ? root.bridge.formationSummary : ""
            font: ui.theme.bodyBoldFont
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 4
        }

        // Formação salva
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            StyledDropdown {
                id: savedPicker

                Layout.fillWidth: true

                model: root.savedModel()
                currentIndex: -1
                indeterminateText: qsTrc("atelier", "Formação salva")

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart
                navigation.column: 0

                onActivated: function(index, value) {
                    savedPicker.currentIndex = index
                    root.bridge.loadSavedFormation(value)
                }
            }

            FlatButton {
                text: qsTrc("atelier", "Apagar")
                minWidth: 0
                enabled: savedPicker.currentIndex >= 0 && savedPicker.currentIndex < savedPicker.count

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart
                navigation.column: 1

                onClicked: {
                    root.bridge.deleteFormation(savedPicker.currentValue)
                    savedPicker.currentIndex = -1
                }
            }
        }

        // Big band: a formação pronta, a partitura nova e o tipo da obra
        BigBandBox {
            id: bigbandBox

            bridge: root.bridge
            navigationPanel: root.navigationPanel
            navigationRowStart: root.navigationRowStart + 900
        }

        SeparatorLine {
            Layout.fillWidth: true
        }

        // Instrumentos por família, com − e +
        StyledFlickable {
            id: instrumentFlickable

            Layout.fillWidth: true
            Layout.fillHeight: true

            contentWidth: width
            contentHeight: instrumentColumn.implicitHeight

            Column {
                id: instrumentColumn

                width: instrumentFlickable.width - 12
                spacing: 4

                Repeater {
                    model: root.bridge ? root.bridge.instruments : []

                    delegate: Column {
                        id: entry

                        required property var modelData
                        required property int index

                        readonly property int count: {
                            const dependency = root.bridge.formation
                            return root.bridge.formationCount(entry.modelData.id)
                        }

                        // Instrumentos que dividem a pauta por padrão (flauta, trompa...) deixam escolher 1 ou 2 por pauta.
                        readonly property bool canSplit: entry.modelData.defaultPerStaff === 2
                        readonly property int perStaff: {
                            const dependency = root.bridge.formation
                            return root.bridge.formationPerStaff(entry.modelData.id)
                        }

                        width: instrumentColumn.width
                        spacing: 2

                        StyledTextLabel {
                            width: parent.width
                            height: visible ? implicitHeight + 8 : 0

                            visible: entry.modelData.firstOfFamily === true
                            text: entry.modelData.familyName
                            font: ui.theme.bodyBoldFont
                            horizontalAlignment: Text.AlignLeft
                            verticalAlignment: Text.AlignBottom
                        }

                        RowLayout {
                            width: parent.width
                            spacing: 6

                            StyledTextLabel {
                                Layout.fillWidth: true

                                text: entry.modelData.name
                                horizontalAlignment: Text.AlignLeft
                                opacity: entry.count > 0 ? 1 : 0.7
                            }

                            FlatButton {
                                text: "−"
                                minWidth: 0
                                enabled: entry.count > 0
                                accessible.name: qsTrc("atelier", "Menos %1").arg(entry.modelData.name)

                                navigation.panel: root.navigationPanel
                                navigation.row: root.navigationRowStart + 4 + entry.index
                                navigation.column: 0

                                onClicked: root.bridge.adjustFormation(entry.modelData.id, -1)
                            }

                            StyledTextLabel {
                                Layout.preferredWidth: 20

                                text: entry.count
                                font: ui.theme.bodyBoldFont
                            }

                            FlatButton {
                                text: "+"
                                minWidth: 0
                                enabled: entry.count < 8
                                accessible.name: qsTrc("atelier", "Mais %1").arg(entry.modelData.name)

                                navigation.panel: root.navigationPanel
                                navigation.row: root.navigationRowStart + 4 + entry.index
                                navigation.column: 1

                                onClicked: root.bridge.adjustFormation(entry.modelData.id, 1)
                            }
                        }

                        // Instrumentistas por pauta (só flauta, trompa... que dividem a pauta por padrão), logo abaixo do nome.
                        FlatButton {
                            visible: entry.canSplit && entry.count > 0
                            text: entry.perStaff === 2 ? qsTrc("atelier", "2 por pauta") : qsTrc("atelier", "1 por pauta")
                            minWidth: 0
                            accentButton: entry.perStaff === 2
                            accessible.name: qsTrc("atelier", "Instrumentistas por pauta, %1: %2").arg(entry.modelData.name).arg(entry.perStaff)

                            navigation.panel: root.navigationPanel
                            navigation.row: root.navigationRowStart + 4 + entry.index
                            navigation.column: 2

                            onClicked: root.bridge.setPerStaff(entry.modelData.id, entry.perStaff === 2 ? 1 : 2)
                        }
                    }
                }
            }
        }

        StyledTextLabel {
            Layout.fillWidth: true

            visible: root.bridge && root.bridge.instruments.length === 0
            text: qsTrc("atelier", "A lista de instrumentos aparece quando o cérebro está conectado.")
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 3
            opacity: 0.7
        }

        StyledTextLabel {
            Layout.fillWidth: true

            visible: root.bridge && root.bridge.formationNotice !== ""
            text: root.bridge ? root.bridge.formationNotice : ""
            horizontalAlignment: Text.AlignLeft
            wrapMode: Text.WordWrap
            maximumLineCount: 4
        }

        // Salvar como...
        RowLayout {
            Layout.fillWidth: true
            spacing: 6

            TextInputField {
                id: nameInput

                Layout.fillWidth: true
                Layout.preferredWidth: 100   // sem isto o campo usa a largura da linha e o layout entra em laço

                hint: qsTrc("atelier", "Nome da formação")
                currentText: root.formationName

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 1

                onTextChanged: function(newTextValue) {
                    root.formationName = newTextValue
                }

                onAccepted: saveButton.clicked(null)
            }

            FlatButton {
                id: saveButton

                text: qsTrc("atelier", "Salvar como…")
                minWidth: 0

                navigation.panel: root.navigationPanel
                navigation.row: root.navigationRowStart + 2

                onClicked: root.bridge.saveFormation(root.formationName)
            }
        }

        FlatButton {
            Layout.fillWidth: true

            text: qsTrc("atelier", "Limpar formação")
            enabled: root.bridge && root.bridge.formation.length > 0

            navigation.panel: root.navigationPanel
            navigation.row: root.navigationRowStart + 3

            onClicked: root.bridge.clearFormation()
        }
    }
}
