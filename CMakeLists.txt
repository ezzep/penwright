cmake_minimum_required(VERSION 3.21)
project(penwright VERSION 0.12.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(WITH_KF6 "Use KDE Frameworks 6 (configurable toolbars and shortcuts, KDE integration)" ON)
# Qt WebEngine doesn't exist for MinGW, which the Windows build uses.
if(WIN32)
    set(PENWRIGHT_CLAUDE_DEFAULT OFF)
else()
    set(PENWRIGHT_CLAUDE_DEFAULT ON)
endif()
option(WITH_CLAUDE_PANEL "Claude side panel (needs Qt WebEngine)" ${PENWRIGHT_CLAUDE_DEFAULT})
option(BUILD_TESTING "Build the engine smoke test" ON)
set(LIBREOFFICE_PROGRAM_DIR "/usr/lib/libreoffice/program" CACHE PATH
    "Directory holding the LibreOffice program files (libmergedlo.so)")

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network PrintSupport)
# Printing draws the engine's PDF export with Poppler (Arch: poppler-qt6, Debian/Ubuntu: libpoppler-qt6-dev).
find_package(PkgConfig REQUIRED)
pkg_check_modules(POPPLER_QT6 REQUIRED IMPORTED_TARGET poppler-qt6)

set(HAVE_KF6 OFF)
if(WITH_KF6)
    find_package(ECM 6.0 NO_MODULE)
    if(ECM_FOUND)
        list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
        include(KDEInstallDirs)
        find_package(KF6 6.0 COMPONENTS CoreAddons I18n XmlGui ConfigWidgets)
        if(KF6CoreAddons_FOUND AND KF6I18n_FOUND AND KF6XmlGui_FOUND AND KF6ConfigWidgets_FOUND)
            set(HAVE_KF6 ON)
        endif()
    endif()
    if(NOT HAVE_KF6)
        message(WARNING "KDE Frameworks 6 not found: building the plain Qt 6 interface. "
                        "Install extra-cmake-modules, kxmlgui, ki18n, kcoreaddons and kconfigwidgets for the KDE build.")
    endif()
endif()
if(NOT HAVE_KF6)
    include(GNUInstallDirs)
    set(KDE_INSTALL_BINDIR ${CMAKE_INSTALL_BINDIR})
    set(KDE_INSTALL_APPDIR ${CMAKE_INSTALL_DATADIR}/applications)
    set(KDE_INSTALL_METAINFODIR ${CMAKE_INSTALL_DATADIR}/metainfo)
endif()
message(STATUS "KDE Frameworks 6 interface: ${HAVE_KF6}")

# LibreOfficeKit is header-only on our side: the engine is loaded at run time with dlopen().
# Arch ships the headers in libreoffice-fresh-sdk; some layouts use /usr/include/libreoffice.
find_path(LOK_INCLUDE_DIR LibreOfficeKit/LibreOfficeKit.hxx
          PATH_SUFFIXES libreoffice
          HINTS /usr/include /usr/lib/libreoffice/sdk/include /opt/libreoffice/sdk/include)
if(NOT LOK_INCLUDE_DIR AND (WIN32 OR APPLE))
    # LibreOffice for Windows and macOS ships no LibreOfficeKit headers; use our copy.
    set(LOK_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/libreofficekit" CACHE PATH "" FORCE)
endif()
if(NOT LOK_INCLUDE_DIR)
    message(FATAL_ERROR "LibreOfficeKit headers not found. Install them (Arch: libreoffice-fresh-sdk, "
                        "Debian/Ubuntu: libreofficekit-dev) or set LOK_INCLUDE_DIR.")
endif()

# Dictionaries and word lists live here once installed.
set(PENWRIGHT_DATA_INSTALL_DIR "${CMAKE_INSTALL_PREFIX}/share/penwright")
if(WIN32)
    # LibreOfficeKitInit.h pulls in <windows.h>; keep its macros out of our way.
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

add_library(penwright_engine STATIC
    src/lokengine.cpp
    src/lokdocument.cpp
    src/lokkeys.cpp
    src/lokcommands.cpp
    src/writingtools.cpp
    src/profileconfig.cpp
    src/thesaurus.cpp
    src/batchconvert.cpp
    src/convertcli.cpp
    src/convertrunner.cpp
    src/logoscatalog.cpp
    src/headerfooter.cpp
    src/notes.cpp
    src/review.cpp
)
target_include_directories(penwright_engine PUBLIC ${LOK_INCLUDE_DIR} src)
target_compile_definitions(penwright_engine PUBLIC
    LOK_USE_UNSTABLE_API
    PENWRIGHT_LO_PROGRAM_DIR="${LIBREOFFICE_PROGRAM_DIR}"
    PENWRIGHT_VERSION="${PROJECT_VERSION}"
    PENWRIGHT_INSTALL_DATA_DIR="${PENWRIGHT_DATA_INSTALL_DIR}"
    PENWRIGHT_SOURCE_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
find_package(SQLite3 REQUIRED)
target_link_libraries(penwright_engine PUBLIC Qt6::Core Qt6::Gui SQLite::SQLite3 ${CMAKE_DL_LIBS})

# What only some builds of the window have. Everything that compiles mainwindow.cpp links this.
add_library(penwright_panels INTERFACE)
if(WITH_CLAUDE_PANEL)
    find_package(Qt6 6.4 REQUIRED COMPONENTS WebEngineWidgets)
    add_library(penwright_claude STATIC src/claudepanel.cpp)
    target_include_directories(penwright_claude PUBLIC src)
    target_link_libraries(penwright_claude PUBLIC Qt6::Widgets Qt6::WebEngineWidgets)
    if(HAVE_KF6)
        target_compile_definitions(penwright_claude PRIVATE HAVE_KF6=1)
        target_link_libraries(penwright_claude PRIVATE KF6::I18n)
    endif()
    target_compile_definitions(penwright_panels INTERFACE HAVE_WEBENGINE=1)
    target_link_libraries(penwright_panels INTERFACE penwright_claude)
endif()

add_executable(penwright
    src/main.cpp
    src/mainwindow.cpp
    src/documentview.cpp
    src/actionlayout.cpp
    src/infobox.cpp
    src/pickerbutton.cpp
    src/documentoutline.cpp
    src/thesauruspanel.cpp
    src/languagetoolserver.cpp
    src/theme.cpp
    src/shortcutsdialog.cpp
    src/convertdialog.cpp
    src/logospanel.cpp
    src/findreplacebar.cpp
    src/documentprinter.cpp
    src/pagenumberdialog.cpp
    src/notedialog.cpp
    src/reviewmargin.cpp
    src/ribbonbar.cpp
    src/penwright.qrc
)
if(WIN32)
    # A window app (no console), with the Penwright icon and version on the .exe.
    configure_file(packaging/windows/penwright.rc.in ${CMAKE_CURRENT_BINARY_DIR}/penwright.rc @ONLY)
    target_sources(penwright PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/penwright.rc)
    set_target_properties(penwright PROPERTIES WIN32_EXECUTABLE ON)
endif()
target_link_libraries(penwright PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6)
if(HAVE_KF6)
    target_compile_definitions(penwright PRIVATE HAVE_KF6=1)
    target_link_libraries(penwright PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
endif()

if(APPLE)
    # A Mac app (Penwright.app). packaging/macos/make-app.sh fills it with the word lists,
    # icons, Qt and LibreOffice, and makes the .dmg.
    set_target_properties(penwright PROPERTIES
        MACOSX_BUNDLE TRUE
        OUTPUT_NAME Penwright
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/packaging/macos/Info.plist.in
        MACOSX_BUNDLE_BUNDLE_NAME Penwright
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.ezzep.penwright
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_ICON_FILE penwright.icns)
    install(TARGETS penwright BUNDLE DESTINATION .)
else()
install(TARGETS penwright DESTINATION ${KDE_INSTALL_BINDIR})
install(FILES data/penwright.desktop DESTINATION ${KDE_INSTALL_APPDIR})
# Dolphin's right-click menu (KF6 reads service menus from share/kio/servicemenus).
install(FILES data/penwright-convert.desktop DESTINATION ${CMAKE_INSTALL_PREFIX}/share/kio/servicemenus)
install(FILES data/penwright.metainfo.xml DESTINATION ${KDE_INSTALL_METAINFODIR})
install(FILES data/icons/penwright.svg DESTINATION ${CMAKE_INSTALL_PREFIX}/share/icons/hicolor/scalable/apps)
install(FILES data/hunspell/en_US-large.aff data/hunspell/en_US-large.dic data/hunspell/README_en_US-large.txt
        DESTINATION ${PENWRIGHT_DATA_INSTALL_DIR}/hunspell)
install(FILES data/wordlists/biblical-en.txt DESTINATION ${PENWRIGHT_DATA_INSTALL_DIR}/wordlists)
endif()

if(BUILD_TESTING)
    enable_testing()
    set(PENWRIGHT_TEST_TIMEOUT 300 CACHE STRING "Seconds each test may take")
    find_package(Qt6 REQUIRED COMPONENTS Test)
    # Not a test: a tool for checking LibreOfficeKit by hand on a new platform.
    add_executable(lok_probe tests/lok_probe.cpp)
    target_include_directories(lok_probe PRIVATE ${LOK_INCLUDE_DIR})
    target_compile_definitions(lok_probe PRIVATE LOK_USE_UNSTABLE_API)
    target_link_libraries(lok_probe PRIVATE ${CMAKE_DL_LIBS})
    add_executable(engine_smoke tests/engine_smoke.cpp)
    target_link_libraries(engine_smoke PRIVATE penwright_engine Qt6::Test)
    add_test(NAME engine_smoke COMMAND engine_smoke)
    set_tests_properties(engine_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(engine_gui_smoke tests/engine_gui_smoke.cpp)
    target_link_libraries(engine_gui_smoke PRIVATE penwright_engine Qt6::Widgets Qt6::Test)
    add_test(NAME engine_gui_smoke COMMAND engine_gui_smoke)
    set_tests_properties(engine_gui_smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(writing_tools tests/writing_tools.cpp)
    target_link_libraries(writing_tools PRIVATE penwright_engine Qt6::Network Qt6::Test)
    add_test(NAME writing_tools COMMAND writing_tools)
    set_tests_properties(writing_tools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(themes tests/themes.cpp src/theme.cpp)
    target_link_libraries(themes PRIVATE penwright_engine Qt6::Widgets Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(themes PRIVATE HAVE_KF6=1)
        target_link_libraries(themes PRIVATE KF6::I18n)
    endif()
    add_test(NAME themes COMMAND themes)
    set_tests_properties(themes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(batch_convert tests/batch_convert.cpp src/convertdialog.cpp)
    target_link_libraries(batch_convert PRIVATE penwright_engine Qt6::Widgets Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(batch_convert PRIVATE HAVE_KF6=1)
        target_link_libraries(batch_convert PRIVATE KF6::I18n)
    endif()
    target_compile_definitions(batch_convert PRIVATE
        PENWRIGHT_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/tests/data"
        PENWRIGHT_BINARY="$<TARGET_FILE:penwright>")
    add_dependencies(batch_convert penwright)
    add_test(NAME batch_convert COMMAND batch_convert)
    set_tests_properties(batch_convert PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 600)
    add_executable(languagetool_launch tests/languagetool_launch.cpp src/languagetoolserver.cpp)
    target_link_libraries(languagetool_launch PRIVATE penwright_engine Qt6::Network Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(languagetool_launch PRIVATE HAVE_KF6=1)
        target_link_libraries(languagetool_launch PRIVATE KF6::I18n)
    endif()
    add_test(NAME languagetool_launch COMMAND languagetool_launch)
    set_tests_properties(languagetool_launch PROPERTIES TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    # The whole window, typed into as a person types (needs every window source).
    add_executable(typing tests/typing.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(typing PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(typing PRIVATE HAVE_KF6=1)
        target_link_libraries(typing PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME typing COMMAND typing)
    set_tests_properties(typing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(find_print tests/find_print.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(find_print PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(find_print PRIVATE HAVE_KF6=1)
        target_link_libraries(find_print PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME find_print COMMAND find_print)
    set_tests_properties(find_print PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(header_footer tests/header_footer.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(header_footer PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(header_footer PRIVATE HAVE_KF6=1)
        target_link_libraries(header_footer PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME header_footer COMMAND header_footer)
    set_tests_properties(header_footer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(notes tests/notes.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(notes PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(notes PRIVATE HAVE_KF6=1)
        target_link_libraries(notes PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME notes COMMAND notes)
    set_tests_properties(notes PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    add_executable(review tests/review.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(review PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(review PRIVATE HAVE_KF6=1)
        target_link_libraries(review PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME review COMMAND review)
    set_tests_properties(review PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    if(WITH_CLAUDE_PANEL)
    # Talks to a stand-in chat page on this computer. (CI runs as root, where Chromium has no sandbox.)
    add_executable(claude_panel tests/claude_panel.cpp
        src/mainwindow.cpp src/documentview.cpp src/actionlayout.cpp src/infobox.cpp src/pickerbutton.cpp
        src/documentoutline.cpp src/thesauruspanel.cpp src/languagetoolserver.cpp src/theme.cpp
        src/shortcutsdialog.cpp src/convertdialog.cpp src/logospanel.cpp src/findreplacebar.cpp src/documentprinter.cpp src/pagenumberdialog.cpp src/notedialog.cpp src/reviewmargin.cpp src/ribbonbar.cpp
        src/penwright.qrc)
    target_link_libraries(claude_panel PRIVATE penwright_engine penwright_panels Qt6::Widgets Qt6::Network Qt6::PrintSupport PkgConfig::POPPLER_QT6 Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(claude_panel PRIVATE HAVE_KF6=1)
        target_link_libraries(claude_panel PRIVATE KF6::CoreAddons KF6::I18n KF6::XmlGui KF6::ConfigWidgets)
    endif()
    add_test(NAME claude_panel COMMAND claude_panel)
    set_tests_properties(claude_panel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QTWEBENGINE_DISABLE_SANDBOX=1" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
    endif()
    add_executable(logos_catalog tests/logos_catalog.cpp src/logospanel.cpp)
    target_link_libraries(logos_catalog PRIVATE penwright_engine Qt6::Widgets Qt6::Test)
    if(HAVE_KF6)
        target_compile_definitions(logos_catalog PRIVATE HAVE_KF6=1)
        target_link_libraries(logos_catalog PRIVATE KF6::I18n)
    endif()
    add_test(NAME logos_catalog COMMAND logos_catalog)
    set_tests_properties(logos_catalog PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT ${PENWRIGHT_TEST_TIMEOUT})
endif()
