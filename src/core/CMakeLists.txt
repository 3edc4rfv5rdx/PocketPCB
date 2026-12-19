# Logic library: data model and all logic. QtCore/QtGui only, never QtWidgets.
add_library(pocketpcb_core STATIC
    units.h units.cpp
    autoplace.h autoplace.cpp
    autoroute.h autoroute.cpp
    channels.h channels.cpp
    updatecheck.h updatecheck.cpp
    version.h version.cpp
    board.h board.cpp
    boardcopper.h boardcopper.cpp
    boardprint.h boardprint.cpp
    boardedit.h boardedit.cpp
    boardupdate.h boardupdate.cpp
    textplace.h textplace.cpp
    gateswap.h gateswap.cpp
    trackdetour.h trackdetour.cpp
    trackedit.h trackedit.cpp
    bom.h bom.cpp
    contacts.h contacts.cpp
    coppershape.h coppershape.cpp
    document.h document.cpp
    footprint.h footprint.cpp
    footprintedit.h footprintedit.cpp
    gerber.h gerber.cpp
    graphic.h graphic.cpp
    graphicedit.h graphicedit.cpp
    isometric.h isometric.cpp
    gridroute.h gridroute.cpp
    routecosts.h
    grid.h grid.cpp
    joins.h
    jsonio.h jsonio.cpp
    libraryfile.h libraryfile.cpp
    libraryimport.h libraryimport.cpp
    objectid.h objectid.cpp
    outline.h outline.cpp
    paint.h paint.cpp
    part.h part.cpp
    partedit.h partedit.cpp
    point.h
    project.h project.cpp
    ratsnest.h ratsnest.cpp
    reference.h reference.cpp
    smdreference.h smdreference.cpp
    projectview.h projectview.cpp
    projectversions.h projectversions.cpp
    versiondiff.h versiondiff.cpp
    library.h library.cpp
    drc.h drc.cpp
    erc.h erc.cpp
    netlist.h netlist.cpp
    schematic.h schematic.cpp
    sheetedit.h sheetedit.cpp
    stephistory.h stephistory.cpp
    strokefont.h strokefont.cpp strokefont_data.cpp
    symbol.h symbol.cpp
    symboledit.h symboledit.cpp
    symbolpieces.h symbolpieces.cpp
    wiring.h wiringdetail.h wiregeometry.cpp wireroute.cpp wirefollow.cpp wireedit.cpp wireguard.cpp
    zipfile.h zipfile.cpp
    zonefill.h zonefill.cpp
)
target_include_directories(pocketpcb_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# zlib unpacks the zip archives of the project's versions.
find_package(ZLIB REQUIRED)
target_link_libraries(pocketpcb_core PUBLIC Qt6::Core Qt6::Gui PRIVATE ZLIB::ZLIB)
# The version and the build date are compiled into version.cpp only;
# everything else calls appVersion() and appBuildDate(). Given to that file
# alone: they change with every build, and would compile the whole target again.
set_property(SOURCE version.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    PPCB_VERSION="${PROJECT_VERSION}" PPCB_BUILD_DATE="${PPCB_BUILD_DATE}")
