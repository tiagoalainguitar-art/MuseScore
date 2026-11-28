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

// Versões da obra: fotos de um trecho (ou da obra inteira) para comparar com o que está agora e para voltar atrás.
Item {
    id: root

    property var bridge: null
    property NavigationPanel navigationPanel: null
    property int navigationRowStart: 6000

    property string notice: ""
    property var versions: []
    property string versionName: ""
    property string versionNote: ""
    property string versionBranch: ""
    property string compareText: ""
    readonly property string selText: root.bridge ? root.bridge.selectionInfo : ""

    function call(key, verb, path, body, opts) {
        root.notice = ""
        root.compareText = ""
        root.bridge.callTool(key, verb, path, body, opts)
    }

    function loadVersions() {
        if (!root.bridge || root.bridge.workId === "") {
            root.versions = []
            return
        }
        root.bridge.callTool("versions", "GET", "/v1/versions?work=" + encodeURIComponent(root.bridge.workId), {}, {})
    }

    function versionRegion(v) {
        // A passagem de uma versão guardada: posições e fichas das pautas
        const parts = []
        for (let i = 0; i < v.tokens.length; ++i) {
            if (v.tokens[i] !== "") {
                parts.push(v.tokens[i])
            }
        }
        return { first: v.start_index, last: v.end_index, parts: parts }
    }

    onVisibleChanged: {
        if (visible && root.bridge) {
            root.loadVersions()
        }
    }

    Connections {
        target: root.bridge

        function onWorkIdChanged() {
            root.versions = []
            if (root.visible) {
                root.loadVersions()
            }
        }

        function onToolFinished(key, ok, data, message) {
            if (key === "versions") {
                if (ok) {
                    root.versions = data.versoes
                }
            } else if (key === "versionSave" || key === "versionDelete") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.versionName = ""
                    root.versionNote = ""
                    root.loadVersions()
                }
            } else if (key === "versionCompare") {
                root.notice = ok ? "" : message
                if (ok) {
                    root.compareText = (data.resumo || []).join("\n")
                }
            } else if (key === "versionRestore") {
                root.notice = ok ? "" : message
                root.loadVersions()
            }
        }
    }

    StyledFlickable {
        id: flick

        anchors.fill: parent
        clip: true

        contentWidth: width
        contentHeight: column.implicitHeight

        ScrollBar.vertical: StyledScrollBar {}

        ColumnLayout {
            id: column

            width: flick.width - 12
            spacing: 8

            NoticeStrip {
                text: root.notice
            }

            Lbl {
                text: qsTrc("atelier", "Guarde uma foto de um trecho antes de mexer, compare com o que está agora e volte quando quiser.")
                dim: true
                maximumLineCount: 5
            }

            Lbl {
                text: root.selText !== "" ? qsTrc("atelier", "Selecionado: %1").arg(root.selText) : qsTrc("atelier", "Nada selecionado: a versão será da obra inteira.")
                dim: true
            }

            TextBox {
                hint: qsTrc("atelier", "Nome da versão")
                view: root
                nav: 0
                value: root.versionName
                onValueChanged: root.versionName = value
            }

            TextBox {
                hint: qsTrc("atelier", "Anotação (opcional)")
                view: root
                nav: 1
                value: root.versionNote
                onValueChanged: root.versionNote = value
            }

            TextBox {
                hint: qsTrc("atelier", "Linha de trabalho (opcional, ex.: ideia B)")
                view: root
                nav: 2
                value: root.versionBranch
                onValueChanged: root.versionBranch = value
            }

            Btn {
                Layout.fillWidth: true

                text: root.selText !== "" ? qsTrc("atelier", "Guardar versão do trecho selecionado") : qsTrc("atelier", "Guardar versão da obra inteira")
                accentButton: true
                enabled: root.bridge && root.bridge.connected && root.bridge.workId !== "" && !root.bridge.workBusy
                view: root
                nav: 3
                onClicked: root.call("versionSave", "POST", "/v1/versions",
                                     { "work_id": root.bridge.workId, "name": root.versionName, "branch": root.versionBranch !== "" ? root.versionBranch : "principal", "note": root.versionNote },
                                     { "selection": "all" })
            }

            Lbl {
                visible: root.bridge && root.bridge.workId === ""
                text: qsTrc("atelier", "Abra uma partitura para guardar versões.")
                dim: true
            }

            Repeater {
                model: root.versions

                delegate: ColumnLayout {
                    id: version

                    required property var modelData
                    required property int index

                    Layout.fillWidth: true
                    spacing: 4

                    SeparatorLine {
                        Layout.fillWidth: true
                    }

                    Lbl {
                        text: version.modelData.name
                        bold: true
                    }

                    Lbl {
                        text: qsTrc("atelier", "Linha %1 · compassos %2 a %3 · %4").arg(version.modelData.branch).arg(version.modelData.start_measure)
                              .arg(version.modelData.end_measure).arg(version.modelData.created.substring(0, 10))
                              + (version.modelData.note ? "\n" + version.modelData.note : "")
                        dim: true
                        maximumLineCount: 4
                    }

                    Flow {
                        Layout.fillWidth: true
                        spacing: 6

                        Btn {
                            text: qsTrc("atelier", "Comparar com agora")
                            enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                            accessible.name: qsTrc("atelier", "Comparar a versão %1 com o que está agora").arg(version.modelData.name)
                            view: root
                            nav: 10 + version.index * 3
                            onClicked: {
                                const region = root.versionRegion(version.modelData)
                                root.call("versionCompare", "POST", "/v1/versions/compare",
                                          { "work_id": root.bridge.workId, "a": version.modelData.id, "so_diferencas": true },
                                          { "selection": "region", "selectionField": "atual", "first": region.first, "last": region.last, "parts": region.parts })
                            }
                        }

                        Btn {
                            text: qsTrc("atelier", "Restaurar")
                            enabled: root.bridge && root.bridge.connected && !root.bridge.workBusy
                            accessible.name: qsTrc("atelier", "Restaurar a versão %1").arg(version.modelData.name)
                            view: root
                            nav: 11 + version.index * 3
                            onClicked: {
                                const region = root.versionRegion(version.modelData)
                                root.call("versionRestore", "POST", "/v1/versions/restore",
                                          { "work_id": root.bridge.workId, "id": version.modelData.id },
                                          { "busy": true, "label": qsTrc("atelier", "Restaurando a versão"), "selection": "region", "selectionField": "foto_antes",
                                              "first": region.first, "last": region.last, "parts": region.parts, "apply": "proposal" })
                            }
                        }

                        Btn {
                            text: qsTrc("atelier", "Apagar")
                            accessible.name: qsTrc("atelier", "Apagar a versão %1").arg(version.modelData.name)
                            view: root
                            nav: 12 + version.index * 3
                            onClicked: root.call("versionDelete", "DELETE", "/v1/versions/" + encodeURIComponent(version.modelData.id) + "?work=" + encodeURIComponent(root.bridge.workId), {}, {})
                        }
                    }
                }
            }

            Lbl {
                visible: root.versions.length === 0 && root.bridge && root.bridge.workId !== ""
                text: qsTrc("atelier", "Nenhuma versão guardada ainda.")
                dim: true
            }

            Lbl {
                visible: root.compareText !== ""
                text: root.compareText
                maximumLineCount: 20
            }
        }
    }
}
