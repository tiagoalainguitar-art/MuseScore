# SPDX-License-Identifier: GPL-3.0-only
#
# Atelier: assistente de composição orquestral dentro do MuseScore.

muse_create_qml_module(atelier_qml FOR atelier)

qt_add_qml_module(atelier_qml
    URI MuseScore.Atelier
    VERSION 1.0
    SOURCES
        atelierbridge.cpp
        atelierbridge.h
        atelierbridge_ferramentas.cpp
        atelierbridge_celular.cpp
        atelierbridge_testes.cpp
        atelierbridge_onda.cpp
        atelierbridge_onda_testes.cpp
        atelierbridge_gravar.cpp
        atelierutil.h
    QML_FILES
        AtelierPanel.qml
        ChatView.qml
        FormationView.qml
        NotebookView.qml
        IdeasView.qml
        IdeasTab.qml
        CelularView.qml
        BackupsView.qml
        NoticeStrip.qml
        SubTabs.qml
        Lbl.qml
        Btn.qml
        TextBox.qml
        Stepper.qml
        OptionsList.qml
        ComporView.qml
        VersionsView.qml
        HistoryView.qml
        TabMenu.qml
        SubNav.qml
        LibraryView.qml
        VoiceView.qml
        ReaperView.qml
        MicButton.qml
        DictationBar.qml
        GuideImport.qml
        BigBandView.qml
        BigBandBox.qml
        GravarView.qml
        HintsEditor.qml
    IMPORTS
        TARGET muse_ui_qml
        TARGET muse_uicomponents_qml
)

target_link_libraries(atelier_qml PRIVATE Qt::Network)

fixup_qml_module_dependencies(atelier_qml)
