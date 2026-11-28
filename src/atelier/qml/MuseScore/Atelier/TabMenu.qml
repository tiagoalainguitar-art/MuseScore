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

// Lista de abas em grupos ("Escrever", "Obra"...), numa linha só de qualquer largura. Os títulos dos grupos não se escolhem.
Item {
    id: root

    property var groups: []             // [{ "title": "...", "items": [{ "label": "...", "stack": 0 }] }]
    property int current: 0
    property NavigationPanel navigationPanel: null
    property int navigationRow: 0

    signal picked(int stack)

    implicitHeight: button.implicitHeight

    function open() {
        popup.open()
    }

    function labelOf(stack) {
        for (let g = 0; g < root.groups.length; ++g) {
            for (let i = 0; i < root.groups[g].items.length; ++i) {
                if (root.groups[g].items[i].stack === stack) {
                    return root.groups[g].items[i].label
                }
            }
        }
        return ""
    }

    FlatButton {
        id: button

        anchors.fill: parent

        text: root.labelOf(root.current) + "  ▾"
        accentButton: popup.opened
        minWidth: 0

        navigation.panel: root.navigationPanel
        navigation.row: root.navigationRow
        navigation.column: 0

        onClicked: popup.opened ? popup.close() : popup.open()
    }

    Popup {
        id: popup

        y: root.height + 2
        width: root.width
        padding: 6
        closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside

        background: Rectangle {
            color: ui.theme.backgroundPrimaryColor
            border.color: ui.theme.strokeColor
            border.width: 1
            radius: 4
        }

        contentItem: Column {
            spacing: 2

            Repeater {
                model: root.groups

                delegate: Column {
                    id: group

                    required property var modelData
                    required property int index

                    width: popup.availableWidth
                    spacing: 2

                    StyledTextLabel {
                        width: parent.width
                        topPadding: group.index > 0 ? 6 : 0

                        text: group.modelData.title
                        font: ui.theme.bodyBoldFont
                        horizontalAlignment: Text.AlignLeft
                        opacity: 0.6
                    }

                    Repeater {
                        model: group.modelData.items

                        delegate: FlatButton {
                            id: entry

                            required property var modelData
                            required property int index

                            width: group.width

                            text: entry.modelData.label
                            accentButton: root.current === entry.modelData.stack
                            minWidth: 0

                            navigation.panel: root.navigationPanel
                            navigation.row: root.navigationRow + 1 + group.index
                            navigation.column: entry.index

                            onClicked: {
                                popup.close()
                                root.picked(entry.modelData.stack)
                            }
                        }
                    }
                }
            }
        }
    }
}
