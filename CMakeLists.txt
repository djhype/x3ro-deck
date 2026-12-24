# SPDX-FileCopyrightText: 2026 x3ro
# SPDX-License-Identifier: GPL-3.0-or-later

cmake_minimum_required(VERSION 3.24)
project(x3ro-deck VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(X3RO_DECK_WERROR "Treat compiler warnings as errors" OFF)

# MSVC is also set for clang-cl, which takes MSVC-style flags.
function(x3ro_deck_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ${X3RO_DECK_WERROR})
endfunction()

option(X3RO_DECK_CORE_ONLY "Skip the GUI app and its Qt Quick dependency: build the controller, backends, hook, daemon and tests" OFF)

# 6.4 is what Ubuntu 24.04 and Debian 12 ship.
find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Network)
# The built-in terminal's emulator: the system's libvterm through pkg-config,
# else (Windows, or -DX3RO_DECK_BUNDLED_VTERM=ON) the release tarball built here.
option(X3RO_DECK_BUNDLED_VTERM "Build libvterm from its release tarball instead of using the system's" OFF)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND AND NOT X3RO_DECK_BUNDLED_VTERM)
    pkg_check_modules(vterm IMPORTED_TARGET vterm>=0.3)
endif()
if(NOT vterm_FOUND)
    enable_language(C)
    include(FetchContent)
    FetchContent_Declare(libvterm
        URL https://www.leonerd.org.uk/code/libvterm/libvterm-0.3.3.tar.gz
        URL_HASH SHA256=09156f43dd2128bd347cbeebe50d9a571d32c64e0cf18d211197946aff7226e0
        SOURCE_SUBDIR no-cmake-here)
    FetchContent_MakeAvailable(libvterm)
    file(GLOB vterm_sources ${libvterm_SOURCE_DIR}/src/*.c)
    add_library(vterm_bundled STATIC ${vterm_sources})
    target_include_directories(vterm_bundled PUBLIC ${libvterm_SOURCE_DIR}/include PRIVATE ${libvterm_SOURCE_DIR}/src)
    set_target_properties(vterm_bundled PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(vterm_bundled PRIVATE /w)
    else()
        target_compile_options(vterm_bundled PRIVATE -w)
    endif()
    add_library(PkgConfig::vterm ALIAS vterm_bundled)
endif()

# forkpty: libutil on Linux, libSystem on macOS.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(X3RO_DECK_PTY_LIBS util)
else()
    set(X3RO_DECK_PTY_LIBS)
endif()

# The x3ro-deck-sessiond wire protocol and the attach client: QtCore only.
add_library(x3ro-deck-sessionproto STATIC src/SessiondProtocol.cpp
    $<IF:$<BOOL:${WIN32}>,attach/AttachClientWin.cpp,attach/AttachClient.cpp>)
x3ro_deck_set_warnings(x3ro-deck-sessionproto)
target_include_directories(x3ro-deck-sessionproto PUBLIC src attach common)
target_link_libraries(x3ro-deck-sessionproto PUBLIC Qt6::Core Qt6::Network)

# What runs in a session's terminal, for the daemon's pane poll. One platform
# file per OS; the others report nothing for now.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(X3RO_DECK_PROCESSINFO_PLATFORM src/ProcessInfoLinux.cpp)
elseif(APPLE)
    set(X3RO_DECK_PROCESSINFO_PLATFORM src/ProcessInfoMac.cpp)
elseif(WIN32)
    set(X3RO_DECK_PROCESSINFO_PLATFORM src/ProcessInfoWin.cpp)
else()
    set(X3RO_DECK_PROCESSINFO_PLATFORM src/ProcessInfoNone.cpp)
endif()
add_library(x3ro-deck-processinfo STATIC src/ProcessInfo.cpp ${X3RO_DECK_PROCESSINFO_PLATFORM})
x3ro_deck_set_warnings(x3ro-deck-processinfo)
target_include_directories(x3ro-deck-processinfo PUBLIC src)
target_link_libraries(x3ro-deck-processinfo PUBLIC Qt6::Core)

# The daemon's per-session screen model, which redraws a session on attach.
add_library(x3ro-deck-sessionscreen STATIC src/SessionScreen.cpp)
x3ro_deck_set_warnings(x3ro-deck-sessionscreen)
target_include_directories(x3ro-deck-sessionscreen PUBLIC src)
target_link_libraries(x3ro-deck-sessionscreen PUBLIC Qt6::Core PkgConfig::vterm)

if(TRUE)
    # Owns agent PTYs (forkpty, or ConPTY on Windows) so agents outlive the
    # GUI (sessionBackend "daemon").
    add_executable(x3ro-deck-sessiond sessiond/main.cpp sessiond/Daemon.cpp)
    x3ro_deck_set_warnings(x3ro-deck-sessiond)
    target_link_libraries(x3ro-deck-sessiond PRIVATE x3ro-deck-sessionproto x3ro-deck-sessionscreen x3ro-deck-processinfo Qt6::Network ${X3RO_DECK_PTY_LIBS})

    # `x3ro-deck attach` without the GUI's libraries; the agent terminals run it.
    add_executable(x3ro-deck-attach attach/main.cpp)
    x3ro_deck_set_warnings(x3ro-deck-attach)
    target_link_libraries(x3ro-deck-attach PRIVATE x3ro-deck-sessionproto)
endif()

# Desktop integration backends, one set per OS.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Qt6 6.4 REQUIRED COMPONENTS DBus)
    # X11 window activation; Wayland needs nothing beyond Qt.
    pkg_check_modules(xcb IMPORTED_TARGET xcb)
    set(X3RO_DECK_DESKTOP_PLATFORM src/FreedesktopNotifier.cpp src/PortalGlobalHotkey.cpp)
    set(X3RO_DECK_DESKTOP_LIBS Qt6::DBus)
    if(xcb_FOUND)
        list(APPEND X3RO_DECK_DESKTOP_LIBS PkgConfig::xcb)
    endif()
elseif(APPLE)
    # UNUserNotificationCenter and Carbon hot keys, in Objective-C++
    # (manual retain/release).
    enable_language(OBJCXX)
    set(X3RO_DECK_DESKTOP_PLATFORM src/MacNotifier.mm src/MacGlobalHotkey.mm src/TerminalAppSettings.mm)
    set_source_files_properties(src/MacNotifier.mm src/MacGlobalHotkey.mm src/TerminalAppSettings.mm PROPERTIES COMPILE_OPTIONS -fno-objc-arc)
    set(X3RO_DECK_DESKTOP_LIBS "-framework Foundation" "-framework AppKit" "-framework UserNotifications" "-framework Carbon")
elseif(WIN32)
    # Toasts through C++/WinRT (Windows SDK headers) and RegisterHotKey.
    set(X3RO_DECK_DESKTOP_PLATFORM src/WinNotifier.cpp src/WinGlobalHotkey.cpp)
    set(X3RO_DECK_DESKTOP_LIBS windowsapp ole32 shell32 propsys user32)
else()
    set(X3RO_DECK_DESKTOP_PLATFORM src/NotifierNone.cpp src/GlobalHotkeyNone.cpp)
    set(X3RO_DECK_DESKTOP_LIBS)
endif()

# The app minus its Qt Quick window, so tests and headless builders can link
# it.
add_library(x3ro-deck-base STATIC
    src/Config.cpp
    src/ConfigMigrations.cpp
    src/CheckoutChanges.cpp
    src/DockerClient.cpp
    src/DockerEndpoint.cpp
    src/AgentBus.cpp
    common/x3ro-deck-socket.h
    src/SessionBackend.h
    src/TmuxManager.cpp
    src/DaemonBackend.cpp
    src/GitWatcher.cpp
    src/PrWatcher.cpp
    src/Models.cpp
    src/Paths.cpp
    src/AppController.cpp
    src/SettingsDialog.cpp
    src/TerminalChannel.h
    $<IF:$<BOOL:${WIN32}>,src/PtyChannelNone.cpp,src/PtyChannel.cpp>
    # Listed so AUTOMOC finds it when PtyChannel.cpp is left out.
    src/PtyChannel.h
    src/SessiondChannel.cpp
    src/TerminalAppearance.cpp
    src/SessionShell.cpp
    src/Dependencies.cpp
    src/Worktrees.cpp
    src/HookInstaller.cpp
    src/CommandDetector.cpp
    src/ConfigWatcher.cpp
    src/ToolchainDetectors.cpp
    src/QuickCommands.cpp
    src/SwitchingBackend.cpp
    src/ComposeFiles.cpp
    src/PortProbe.cpp
    src/ListeningPorts.cpp
    src/Shortcuts.cpp
    src/DemoMode.cpp
    src/AppTheme.cpp
    src/DeckDialog.h
    src/AboutDialog.cpp
    src/ThemeEditor.cpp
    src/SingleInstance.cpp
    src/TrayIcon.cpp
    src/Notifier.h
    src/GlobalHotkey.h
    src/WindowActivation.cpp
    ${X3RO_DECK_DESKTOP_PLATFORM}
    src/TerminalProfile.cpp
    src/TerminalSettingsSource.cpp
    src/TerminalSettings.cpp
    src/KonsoleSettings.cpp
    src/GpuTerminalSettings.cpp
    src/DconfTerminalSettings.cpp
    src/DesktopTerminalSettings.cpp
    src/ITerm2Settings.cpp
    src/WindowsTerminalSettings.cpp
    src/TerminalScreen.cpp
    src/TerminalView.cpp
)
x3ro_deck_set_warnings(x3ro-deck-base)
target_include_directories(x3ro-deck-base PUBLIC src common)
target_link_libraries(x3ro-deck-base PUBLIC x3ro-deck-sessionproto x3ro-deck-sessionscreen x3ro-deck-processinfo Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network PkgConfig::vterm ${X3RO_DECK_PTY_LIBS} ${X3RO_DECK_DESKTOP_LIBS})
target_compile_definitions(x3ro-deck-base PRIVATE X3RO_DECK_HAVE_XCB=$<BOOL:${xcb_FOUND}>)
# The theme and the style sheet templates it fills; tests read them too.
qt_add_resources(x3ro-deck-base theme
    PREFIX /
    FILES
        data/style.qss
        data/themes/cyberdecker.json
        data/themes/cyberdecker-light.json
        data/ui/check.svg
        data/ui/chevron-down.svg
        data/ui/close.svg
        data/ui/close-hover.svg
)
# The license and third-party notices the About dialog shows.
qt_add_resources(x3ro-deck-base licenses
    PREFIX /
    FILES
        LICENSE
        data/licenses/LGPL-3.0.txt
        data/licenses/libvterm-MIT.txt
)
set(X3RO_DECK_SOURCE_URL "https://github.com/djhype/x3ro-deck" CACHE STRING "Where the About dialog says the source code is")
target_compile_definitions(x3ro-deck-base PRIVATE X3RO_DECK_SOURCE_URL="${X3RO_DECK_SOURCE_URL}")

# The version the About dialog shows: git describe on every build, so dev
# builds name their commit and pre-releases keep their -rc.N, which
# PROJECT_VERSION cannot hold (cmake/Version.cmake).
set(X3RO_DECK_VERSION_STRING "" CACHE STRING "Version the app shows; empty = from git, else PROJECT_VERSION")
set(x3ro_deck_version_header ${CMAKE_CURRENT_BINARY_DIR}/generated/x3ro-deck-version.h)
set(x3ro_deck_version_cmd ${CMAKE_COMMAND} -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
    -DOUTPUT=${x3ro_deck_version_header} -DFALLBACK=${PROJECT_VERSION}
    -DOVERRIDE=${X3RO_DECK_VERSION_STRING} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/Version.cmake)
execute_process(COMMAND ${x3ro_deck_version_cmd})
add_custom_target(x3ro-deck-version
    COMMAND ${x3ro_deck_version_cmd}
    BYPRODUCTS ${x3ro_deck_version_header}
    VERBATIM)
add_dependencies(x3ro-deck-base x3ro-deck-version)
target_include_directories(x3ro-deck-base PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)

if(NOT X3RO_DECK_CORE_ONLY)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Quick QuickWidgets Qml DBus)

    add_executable(x3ro-deck MACOSX_BUNDLE
        src/main.cpp
        src/MainWindow.cpp
        src/TerminalHost.cpp
        resources.qrc
    )
    if(APPLE)
        # life.x3ro.deck.app with its icon; the helpers live next to the app
        # binary in Contents/MacOS, where it looks for them.
        configure_file(data/macos/Info.plist.in ${CMAKE_CURRENT_BINARY_DIR}/Info.plist @ONLY)
        target_sources(x3ro-deck PRIVATE data/icons/x3ro-deck.icns)
        set_source_files_properties(data/icons/x3ro-deck.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
        set_target_properties(x3ro-deck PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_BINARY_DIR}/Info.plist OUTPUT_NAME x3ro-deck)
    endif()
    if(WIN32)
        # The taskbar icon and version info; no console window.
        configure_file(data/windows/x3ro-deck.rc.in ${CMAKE_CURRENT_BINARY_DIR}/x3ro-deck.rc @ONLY)
        target_sources(x3ro-deck PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/x3ro-deck.rc)
        set_target_properties(x3ro-deck PROPERTIES WIN32_EXECUTABLE ON)
        target_link_libraries(x3ro-deck PRIVATE shell32)
    endif()
    x3ro_deck_set_warnings(x3ro-deck)
    target_link_libraries(x3ro-deck PRIVATE
        x3ro-deck-base
        Qt6::Quick Qt6::QuickWidgets Qt6::Qml Qt6::DBus
    )
endif()

# The hook runs on every agent tool call, so it is plain C++ with no Qt
# dependency: it starts in about a millisecond and never blocks the agent.
# A Unix socket client, or a named-pipe one on Windows.
add_executable(x3ro-deck-hook hook/x3ro-deck-hook.cpp)
x3ro_deck_set_warnings(x3ro-deck-hook)
target_include_directories(x3ro-deck-hook PRIVATE common)
target_compile_options(x3ro-deck-hook PRIVATE $<IF:$<BOOL:${MSVC}>,/O2,-O2>)

if(APPLE AND NOT X3RO_DECK_CORE_ONLY)
    set_target_properties(x3ro-deck-hook x3ro-deck-sessiond x3ro-deck-attach PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/x3ro-deck.app/Contents/MacOS)
endif()

option(BUILD_TESTING "Build the tests" ON)
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests)
endif()

if(APPLE AND NOT X3RO_DECK_CORE_ONLY)
    # One bundle in ~/Applications (or the prefix's Applications), helpers inside.
    install(TARGETS x3ro-deck BUNDLE DESTINATION Applications)
    install(TARGETS x3ro-deck-hook x3ro-deck-sessiond x3ro-deck-attach RUNTIME DESTINATION Applications/x3ro-deck.app/Contents/MacOS)
else()
    if(NOT X3RO_DECK_CORE_ONLY)
        install(TARGETS x3ro-deck RUNTIME DESTINATION bin)
    endif()
    install(TARGETS x3ro-deck-hook x3ro-deck-sessiond x3ro-deck-attach RUNTIME DESTINATION bin)
endif()
if(UNIX AND NOT APPLE)
    # Exec is absolute: Plasma's session PATH lacks ~/.local/bin, which usually
    # comes from a shell rc file that only terminals read.
    configure_file(data/x3ro-deck.desktop.in x3ro-deck.desktop @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/x3ro-deck.desktop DESTINATION share/applications)
    install(FILES data/icons/x3ro-deck.svg DESTINATION share/icons/hicolor/scalable/apps)
    foreach(size 16 22 24 32 48 64 128 256 512)
        install(FILES data/icons/x3ro-deck-${size}.png DESTINATION share/icons/hicolor/${size}x${size}/apps RENAME x3ro-deck.png)
    endforeach()
endif()
