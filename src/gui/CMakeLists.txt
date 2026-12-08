# GUI library: a thin layer over pocketpcb_core. Tests link it too.
add_library(pocketpcb_gui STATIC
    alerts.h alerts.cpp
    appsettings.h appsettings.cpp
    board3dview.h board3dview.cpp
    boardeditor.h boardeditor.cpp
    boardprintdialog.h boardprintdialog.cpp
    bompanel.h bompanel.cpp
    canvasview.h canvasview.cpp
    designviewitem.h designviewitem.cpp
    drcpanel.h drcpanel.cpp
    rulescheck.h rulescheck.cpp
    ercpanel.h ercpanel.cpp
    footprinteditor.h footprinteditor.cpp
    footprintpanels.cpp
    format.h format.cpp
    gerberexport.h gerberexport.cpp
    inplaceedit.h inplaceedit.cpp
    itemchooser.h itemchooser.cpp
    itemeditor.h itemeditor.cpp
    librarytab.h librarytab.cpp
    itempanels.h itempanels.cpp
    language.h language.cpp
    namefield.h namefield.cpp
    libraryeditor.h libraryeditor.cpp
    librarypanel.h librarypanel.cpp
    libraryviewitem.h libraryviewitem.cpp
    lockflash.h lockflash.cpp
    longtexttips.h longtexttips.cpp
    mainwindow.h mainwindow.cpp
    measurement.h measurement.cpp
    netspanel.h netspanel.cpp
    parteditor.h parteditor.cpp
    projectpropertiesdialog.h projectpropertiesdialog.cpp
    propertiespanel.h propertiespanel.cpp
    rectangleboarddialog.h rectangleboarddialog.cpp
    referencedialog.h referencedialog.cpp
    sheeteditor.h sheeteditor.cpp
    sheettabs.h sheettabs.cpp
    swatches.h swatches.cpp
    updater.h updater.cpp
    symboleditor.h symboleditor.cpp
    symbolpanels.cpp
    toolicons.h toolicons.cpp
    updateboarddialog.h updateboarddialog.cpp
    updatepartsdialog.h updatepartsdialog.cpp
    versionspanel.h versionspanel.cpp
    differencespanel.h differencespanel.cpp
    saveprojectdialog.h saveprojectdialog.cpp
    schematicprint.h schematicprint.cpp
    screensizedialog.h screensizedialog.cpp
)
target_include_directories(pocketpcb_gui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(pocketpcb_gui PUBLIC pocketpcb_core Qt6::Widgets Qt6::PrintSupport Qt6::Network)
# Where the program finds the built-in library and the user guide when it
# is not installed.
target_compile_definitions(pocketpcb_gui PRIVATE
    PPCB_SOURCE_LIBRARY_DIR="${PROJECT_SOURCE_DIR}/library"
    PPCB_SOURCE_HELP_FILE="${PROJECT_SOURCE_DIR}/help/help.html")

# Translations: .ts files are compiled to .qm and embedded as resources under
# :/i18n. "cmake --build build --target pocketpcb_gui_lupdate" refreshes the
# .ts files from the sources. English is the language of the code and has
# no file until plural forms need one.
# Strings come from the core library too, so the sources are listed here
# instead of being taken from this target alone.
file(GLOB PPCB_TRANSLATED_SOURCES CONFIGURE_DEPENDS
    ${PROJECT_SOURCE_DIR}/src/core/*.h ${PROJECT_SOURCE_DIR}/src/core/*.cpp
    ${PROJECT_SOURCE_DIR}/src/gui/*.h ${PROJECT_SOURCE_DIR}/src/gui/*.cpp
)
# Every translations/pocketpcb_<code>.ts is a language of the interface.
file(GLOB PPCB_TS_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/translations/pocketpcb_*.ts)
qt_add_translations(pocketpcb_gui
    SOURCES ${PPCB_TRANSLATED_SOURCES}
    TS_FILES ${PPCB_TS_FILES}
    RESOURCE_PREFIX "/i18n"
)
