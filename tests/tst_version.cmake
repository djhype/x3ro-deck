# SPDX-FileCopyrightText: 2026 x3ro
# SPDX-License-Identifier: GPL-3.0-or-later
#
# cmake/Version.cmake on a tree without git (a release tarball): the describe
# git archive substituted into cmake/archive-version.txt, its placeholder, and
# the override.

set(src "${WORK_DIR}/src")
set(out "${WORK_DIR}/version.h")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${src}/cmake")

function(expect archived override want)
    file(WRITE "${src}/cmake/archive-version.txt" "${archived}\n")
    execute_process(COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR=${src} -DOUTPUT=${out} -DFALLBACK=9.9.9
        -DOVERRIDE=${override} -P "${VERSION_SCRIPT}" RESULT_VARIABLE rc)
    file(READ "${out}" header)
    if(NOT rc EQUAL 0 OR NOT header MATCHES "#define X3RO_DECK_VERSION \"([^\"]*)\"" OR NOT CMAKE_MATCH_1 STREQUAL want)
        message(FATAL_ERROR "archive '${archived}', override '${override}': got '${CMAKE_MATCH_1}', want '${want}'")
    endif()
endfunction()

expect("v0.1.1" "" "0.1.1")
expect("v1.2.0-rc.1" "" "1.2.0-rc.1")
expect("v0.1.1-12-gabc1234" "" "0.1.1+12.gabc1234")
expect("v1.2.0-rc.1-3-g0123abc" "" "1.2.0-rc.1+3.g0123abc")
expect("$Format:%(describe:tags=true,match=v[0-9]*)$" "" "9.9.9")
expect("" "" "9.9.9")
expect("v0.1.1" "2.0.0-rc.2" "2.0.0-rc.2")
