# SPDX-FileCopyrightText: 2026 x3ro
# SPDX-License-Identifier: GPL-3.0-or-later

find_package(Qt6 REQUIRED COMPONENTS Test)

if(NOT WIN32)
    # Drives AppController against a private tmux server, so it needs tmux.
    add_executable(tst_sessionflow tst_sessionflow.cpp)
    add_dependencies(tst_sessionflow x3ro-deck-sessiond)
    x3ro_deck_set_warnings(tst_sessionflow)
    target_link_libraries(tst_sessionflow PRIVATE x3ro-deck-base Qt6::Test)
    add_test(NAME sessionflow COMMAND tst_sessionflow)
    set_tests_properties(sessionflow PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 120)
    # The same flow on x3ro-deck-sessiond.
    add_test(NAME sessionflow-daemon COMMAND tst_sessionflow)
    set_tests_properties(sessionflow-daemon PROPERTIES TIMEOUT 120 ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;X3RO_DECK_TEST_BACKEND=daemon;X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
endif()

if(NOT WIN32)
    # Checkout changes applied to a running AppController, on both backends.
    add_executable(tst_livecheckouts tst_livecheckouts.cpp)
    add_dependencies(tst_livecheckouts x3ro-deck-sessiond)
    x3ro_deck_set_warnings(tst_livecheckouts)
    target_link_libraries(tst_livecheckouts PRIVATE x3ro-deck-base Qt6::Test)
    add_test(NAME livecheckouts COMMAND tst_livecheckouts)
    set_tests_properties(livecheckouts PROPERTIES TIMEOUT 300 ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
    add_test(NAME livecheckouts-daemon COMMAND tst_livecheckouts)
    set_tests_properties(livecheckouts-daemon PROPERTIES TIMEOUT 300 ENVIRONMENT
        "QT_QPA_PLATFORM=offscreen;X3RO_DECK_TEST_BACKEND=daemon;X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
endif()

if(NOT WIN32)
    add_executable(tst_sessiond tst_sessiond.cpp)
    x3ro_deck_set_warnings(tst_sessiond)
    target_link_libraries(tst_sessiond PRIVATE x3ro-deck-base Qt6::Test ${X3RO_DECK_PTY_LIBS})
    target_compile_definitions(tst_sessiond PRIVATE X3RO_DECK_ATTACH_PATH="$<TARGET_FILE:x3ro-deck-attach>")
    add_dependencies(tst_sessiond x3ro-deck-sessiond x3ro-deck-attach)
    add_test(NAME sessiond COMMAND tst_sessiond)
    set_tests_properties(sessiond PROPERTIES TIMEOUT 120 ENVIRONMENT "X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
endif()

if(NOT WIN32)
    add_executable(tst_socketpath tst_socketpath.cpp)
    x3ro_deck_set_warnings(tst_socketpath)
    target_link_libraries(tst_socketpath PRIVATE x3ro-deck-base Qt6::Test)
    target_compile_definitions(tst_socketpath PRIVATE X3RO_DECK_HOOK_PATH="$<TARGET_FILE:x3ro-deck-hook>")
    add_dependencies(tst_socketpath x3ro-deck-hook)
    add_test(NAME socketpath COMMAND tst_socketpath)
endif()

if(NOT WIN32)
    add_executable(tst_terminal tst_terminal.cpp)
    x3ro_deck_set_warnings(tst_terminal)
    target_link_libraries(tst_terminal PRIVATE x3ro-deck-base Qt6::Test)
    add_test(NAME terminal COMMAND tst_terminal)
    set_tests_properties(terminal PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(tst_paths tst_paths.cpp)
x3ro_deck_set_warnings(tst_paths)
target_link_libraries(tst_paths PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME paths COMMAND tst_paths)

add_executable(tst_configmigrations tst_configmigrations.cpp)
x3ro_deck_set_warnings(tst_configmigrations)
target_link_libraries(tst_configmigrations PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_configmigrations PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME configmigrations COMMAND tst_configmigrations)

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT X3RO_DECK_CORE_ONLY)
    # The real window over both backends. With no session bus its tray icon,
    # notifications and global shortcut stay off the desktop; a private bus
    # would start portal services that outlive the test and hold its output.
    add_executable(tst_mainwindow tst_mainwindow.cpp ${PROJECT_SOURCE_DIR}/src/MainWindow.cpp
        ${PROJECT_SOURCE_DIR}/src/MainWindow.h ${PROJECT_SOURCE_DIR}/src/TerminalHost.cpp
        ${PROJECT_SOURCE_DIR}/src/TerminalHost.h ${PROJECT_SOURCE_DIR}/resources.qrc)
    add_dependencies(tst_mainwindow x3ro-deck-sessiond x3ro-deck-attach)
    x3ro_deck_set_warnings(tst_mainwindow)
    target_link_libraries(tst_mainwindow PRIVATE x3ro-deck-base Qt6::Quick Qt6::QuickWidgets Qt6::Qml Qt6::DBus Qt6::Test)
    add_test(NAME mainwindow COMMAND tst_mainwindow)
    set_tests_properties(mainwindow PROPERTIES TIMEOUT 120 ENVIRONMENT
        "DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
    add_test(NAME mainwindow-daemon COMMAND tst_mainwindow)
    set_tests_properties(mainwindow-daemon PROPERTIES TIMEOUT 120 ENVIRONMENT
        "DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent;QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software;X3RO_DECK_TEST_BACKEND=daemon;X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
endif()

add_executable(tst_checkoutchanges tst_checkoutchanges.cpp)
x3ro_deck_set_warnings(tst_checkoutchanges)
target_link_libraries(tst_checkoutchanges PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME checkoutchanges COMMAND tst_checkoutchanges)

add_executable(tst_terminalsettings tst_terminalsettings.cpp)
x3ro_deck_set_warnings(tst_terminalsettings)
target_link_libraries(tst_terminalsettings PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_terminalsettings PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME terminalsettings COMMAND tst_terminalsettings)
set_tests_properties(terminalsettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_dockerendpoint tst_dockerendpoint.cpp)
x3ro_deck_set_warnings(tst_dockerendpoint)
target_link_libraries(tst_dockerendpoint PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME dockerendpoint COMMAND tst_dockerendpoint)
set_tests_properties(dockerendpoint PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

find_package(Qt6 COMPONENTS Qml Quick)
if(TARGET Qt6::Quick)
    add_executable(tst_qml tst_qml.cpp)
    x3ro_deck_set_warnings(tst_qml)
    target_link_libraries(tst_qml PRIVATE x3ro-deck-base Qt6::Qml Qt6::Quick Qt6::Test)
    target_compile_definitions(tst_qml PRIVATE X3RO_DECK_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    add_test(NAME qml COMMAND tst_qml)
    set_tests_properties(qml PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software")
endif()

if(NOT WIN32)
    # Forks and talks to Unix sockets directly.
    add_executable(tst_singleinstance tst_singleinstance.cpp)
    x3ro_deck_set_warnings(tst_singleinstance)
    target_link_libraries(tst_singleinstance PRIVATE x3ro-deck-base Qt6::Test)
    add_test(NAME singleinstance COMMAND tst_singleinstance)
endif()

add_executable(tst_trayicon tst_trayicon.cpp)
x3ro_deck_set_warnings(tst_trayicon)
target_link_libraries(tst_trayicon PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME trayicon COMMAND tst_trayicon)
set_tests_properties(trayicon PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Talks to a fake notification server on a private session bus.
    add_executable(tst_notifier tst_notifier.cpp)
    x3ro_deck_set_warnings(tst_notifier)
    target_link_libraries(tst_notifier PRIVATE x3ro-deck-base Qt6::Test Qt6::DBus)
    add_test(NAME notifier COMMAND dbus-run-session -- $<TARGET_FILE:tst_notifier>)
    set_tests_properties(notifier PROPERTIES TIMEOUT 120)
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Talks to a fake GlobalShortcuts portal on a private session bus.
    add_executable(tst_globalhotkey tst_globalhotkey.cpp)
    x3ro_deck_set_warnings(tst_globalhotkey)
    target_link_libraries(tst_globalhotkey PRIVATE x3ro-deck-base Qt6::Test Qt6::DBus)
    add_test(NAME globalhotkey COMMAND dbus-run-session -- $<TARGET_FILE:tst_globalhotkey>)
    set_tests_properties(globalhotkey PROPERTIES TIMEOUT 120)
endif()

add_executable(tst_windowactivation tst_windowactivation.cpp)
x3ro_deck_set_warnings(tst_windowactivation)
target_link_libraries(tst_windowactivation PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME windowactivation COMMAND tst_windowactivation)
set_tests_properties(windowactivation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_dependencies tst_dependencies.cpp)
x3ro_deck_set_warnings(tst_dependencies)
target_link_libraries(tst_dependencies PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME dependencies COMMAND tst_dependencies)

add_executable(tst_worktrees tst_worktrees.cpp)
x3ro_deck_set_warnings(tst_worktrees)
target_link_libraries(tst_worktrees PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME worktrees COMMAND tst_worktrees)

add_executable(tst_theme tst_theme.cpp)
x3ro_deck_set_warnings(tst_theme)
target_link_libraries(tst_theme PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_theme PRIVATE X3RO_DECK_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME theme COMMAND tst_theme)

add_executable(fake_gh fake_gh.cpp)
x3ro_deck_set_warnings(fake_gh)
target_link_libraries(fake_gh PRIVATE Qt6::Core)
add_executable(tst_prwatcher tst_prwatcher.cpp)
x3ro_deck_set_warnings(tst_prwatcher)
target_link_libraries(tst_prwatcher PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_prwatcher PRIVATE FAKE_GH="$<TARGET_FILE:fake_gh>")
add_dependencies(tst_prwatcher fake_gh)
add_test(NAME prwatcher COMMAND tst_prwatcher)

add_executable(tst_about tst_about.cpp)
x3ro_deck_set_warnings(tst_about)
target_link_libraries(tst_about PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME about COMMAND tst_about)
set_tests_properties(about PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
add_test(NAME version COMMAND ${CMAKE_COMMAND} -DVERSION_SCRIPT=${PROJECT_SOURCE_DIR}/cmake/Version.cmake
    -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/version-test -P ${CMAKE_CURRENT_SOURCE_DIR}/tst_version.cmake)

add_executable(tst_hookinstaller tst_hookinstaller.cpp)
x3ro_deck_set_warnings(tst_hookinstaller)
target_link_libraries(tst_hookinstaller PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_hookinstaller PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME hookinstaller COMMAND tst_hookinstaller)

add_executable(tst_quickcommands tst_quickcommands.cpp)
x3ro_deck_set_warnings(tst_quickcommands)
target_link_libraries(tst_quickcommands PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_quickcommands PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME quickcommands COMMAND tst_quickcommands)

if(NOT WIN32)
    # A real private tmux server and x3ro-deck-sessiond, so it needs tmux.
    add_executable(tst_backendswitch tst_backendswitch.cpp)
    add_dependencies(tst_backendswitch x3ro-deck-sessiond)
    x3ro_deck_set_warnings(tst_backendswitch)
    target_link_libraries(tst_backendswitch PRIVATE x3ro-deck-base Qt6::Test)
    add_test(NAME backendswitch COMMAND tst_backendswitch)
    set_tests_properties(backendswitch PROPERTIES TIMEOUT 60 ENVIRONMENT "X3RO_DECK_SESSIOND_BIN=$<TARGET_FILE:x3ro-deck-sessiond>")
endif()

add_executable(tst_compose tst_compose.cpp)
x3ro_deck_set_warnings(tst_compose)
target_link_libraries(tst_compose PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME compose COMMAND tst_compose)

add_executable(tst_themeeditor tst_themeeditor.cpp)
x3ro_deck_set_warnings(tst_themeeditor)
target_link_libraries(tst_themeeditor PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME themeeditor COMMAND tst_themeeditor)
set_tests_properties(themeeditor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_gputerminals tst_gputerminals.cpp)
x3ro_deck_set_warnings(tst_gputerminals)
target_link_libraries(tst_gputerminals PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_gputerminals PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME gputerminals COMMAND tst_gputerminals)
set_tests_properties(gputerminals PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_dconfterminals tst_dconfterminals.cpp)
x3ro_deck_set_warnings(tst_dconfterminals)
target_link_libraries(tst_dconfterminals PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_dconfterminals PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME dconfterminals COMMAND tst_dconfterminals)
set_tests_properties(dconfterminals PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_desktopterminals tst_desktopterminals.cpp)
x3ro_deck_set_warnings(tst_desktopterminals)
target_link_libraries(tst_desktopterminals PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_desktopterminals PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME desktopterminals COMMAND tst_desktopterminals)
set_tests_properties(desktopterminals PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_shortcuts tst_shortcuts.cpp)
x3ro_deck_set_warnings(tst_shortcuts)
target_link_libraries(tst_shortcuts PRIVATE x3ro-deck-base Qt6::Test)
add_test(NAME shortcuts COMMAND tst_shortcuts)

add_executable(tst_iterm2 tst_iterm2.cpp)
x3ro_deck_set_warnings(tst_iterm2)
target_link_libraries(tst_iterm2 PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_iterm2 PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME iterm2 COMMAND tst_iterm2)
set_tests_properties(iterm2 PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(tst_winterminals tst_winterminals.cpp)
x3ro_deck_set_warnings(tst_winterminals)
target_link_libraries(tst_winterminals PRIVATE x3ro-deck-base Qt6::Test)
target_compile_definitions(tst_winterminals PRIVATE X3RO_DECK_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
add_test(NAME winterminals COMMAND tst_winterminals)
set_tests_properties(winterminals PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
