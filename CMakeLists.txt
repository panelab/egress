cmake_minimum_required(VERSION 3.21)
project(Egress VERSION 0.1.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2 Network Sql)
find_package(ZLIB REQUIRED) # unpacks the DB-IP country database
qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(egress src/main.cpp)

if(APPLE)
    enable_language(OBJCXX)
    set(PLATFORM_SOURCES src/platform/Platform_mac.cpp src/platform/Updater_mac.mm)
elseif(WIN32)
    set(PLATFORM_SOURCES src/platform/Platform_win.cpp)
else() # Linux, Android
    set(PLATFORM_SOURCES src/platform/Platform_linux.cpp)
endif()

# Lucide + Simple Icons from Iconify, written by tools/gen_icons.py
file(GLOB ICON_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/icons/*.svg)
# Round country flags (circle-flags), same generator
file(GLOB FLAG_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS qml/flags/*.svg)

set_source_files_properties(qml/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(egress
    URI Egress
    VERSION 1.0
    SOURCES
        src/core/Types.h
        src/core/RowModel.h src/core/RowModel.cpp
        src/core/SortFilterModel.h src/core/SortFilterModel.cpp
        src/core/Classifier.h src/core/Classifier.cpp
        src/core/Sampler.h src/core/Sampler.cpp
        src/core/Monitor.h src/core/Monitor.cpp
        src/core/Sparkline.h src/core/Sparkline.cpp
        src/core/Stroke.h
        src/core/FlowGraph.h src/core/FlowGraph.cpp
        src/core/WorldMap.h src/core/WorldMap.cpp
        src/core/History.h src/core/History.cpp
        src/core/LeakTest.h src/core/LeakTest.cpp
        src/core/Fleet.h src/core/Fleet.cpp
        src/core/Topology.h src/core/Topology.cpp
        src/core/TimeChart.h src/core/TimeChart.cpp
        src/geo/GeoDb.h src/geo/GeoDb.cpp
        src/geo/WorldData.h src/geo/WorldData.cpp
        src/platform/Platform.h src/platform/Platform_common.cpp
        ${PLATFORM_SOURCES}
    QML_FILES
        qml/Main.qml
        qml/Theme.qml
        qml/Icon.qml
        qml/NavItem.qml
        qml/DragArea.qml
        qml/Card.qml
        qml/Chip.qml
        qml/StatusDot.qml
        qml/PageHeader.qml
        qml/SortHeader.qml
        qml/OverviewPage.qml
        qml/MapPage.qml
        qml/WorldPage.qml
        qml/AppsPage.qml
        qml/ConnectionsPage.qml
        qml/InterfacesPage.qml
        qml/TailscalePage.qml
        qml/Segmented.qml
        qml/Banner.qml
        qml/Flag.qml
        qml/PrivacyPage.qml
        qml/TimelinePage.qml
        qml/MachinesPage.qml
    RESOURCES
        ${ICON_FILES}
        ${FLAG_FILES}
)

target_include_directories(egress PRIVATE src src/core)
target_link_libraries(egress PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Network Qt6::Sql ZLIB::ZLIB)
if(WIN32)
    target_link_libraries(egress PRIVATE iphlpapi ws2_32)
endif()

target_compile_definitions(egress PRIVATE EGRESS_VERSION="${PROJECT_VERSION}")

set_target_properties(egress PROPERTIES
    OUTPUT_NAME Egress
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME Egress
    MACOSX_BUNDLE_GUI_IDENTIFIER com.panelab.egress
    # Sparkle compares this with the appcast's sparkle:version.
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_ICON_FILE Egress.icns
    MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/assets/Info.plist.in"
    WIN32_EXECUTABLE TRUE)

if(APPLE)
    # Read by assets/Info.plist.in: the public half of the key releases are signed with.
    file(STRINGS assets/sparkle-public-key.txt EGRESS_SPARKLE_KEY LIMIT_COUNT 1)
    find_library(APPKIT AppKit REQUIRED)
    target_link_libraries(egress PRIVATE ${APPKIT})
    # The app icon, made from assets/icon.svg by tools/make-icns.
    set(EGRESS_ICNS "${CMAKE_CURRENT_BINARY_DIR}/Egress.icns")
    configure_file(assets/icon.icns "${EGRESS_ICNS}" COPYONLY)
    target_sources(egress PRIVATE "${EGRESS_ICNS}")
    set_source_files_properties("${EGRESS_ICNS}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

include(GNUInstallDirs)
install(TARGETS egress BUNDLE DESTINATION . RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
