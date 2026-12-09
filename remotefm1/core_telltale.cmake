# SPDX-License-Identifier: GPL-3.0-only
# TELLTALE (https://github.com/jaak-stjaaques/Telltale): an FM1VST glue (copied into FM1VST's core-glue/dinghy/ by
# .github/workflows/rfm1.yml, beside the Dinghy family's own) over this repository checked out as cores/telltale, in
# its host mode (DINGHY_HOST). platform.c includes "../../tests/host.c" by a relative path (a program: script, WAV,
# main), so clang's -ivfsoverlay maps that path to telltale_host.c, as core_conductor.cmake does. The headers in
# firmware/gen are committed (NO_GEN); the version is tools/build.py's VERSION. The .pool section attribute is the
# device's linker's (-Dsection). store.h reads hal/fm1_flash_map.h (INCLUDES). Public: GPL-3.0-only; the fonts (IBM
# Plex Mono, Terminus) SIL OFL 1.1; the screen mirror MIT (compiled in, idle here).
include(${CMAKE_CURRENT_LIST_DIR}/dinghy.cmake)
set(_tt ${CMAKE_SOURCE_DIR}/cores/telltale)
file(STRINGS ${_tt}/tools/build.py _tt_vl REGEX "^VERSION = \"[0-9.]+\"")
string(REGEX REPLACE "^VERSION = \"([0-9.]+)\".*" "\\1" _tt_ver "${_tt_vl}")
set(_tt_vfs ${CMAKE_BINARY_DIR}/dinghy/telltale_vfs.yaml)
file(WRITE ${_tt_vfs} "{ \"version\": 0, \"case-sensitive\": \"false\", \"roots\": [ { \"type\": \"file\", \"name\": \"${_tt}/tests/host.c\", \"external-contents\": \"${CMAKE_CURRENT_LIST_DIR}/telltale_host.c\" } ] }\n")
fm1_add_core(telltale ${CMAKE_CURRENT_LIST_DIR} SOURCE ${_tt}
             UNIT core_telltale.c DESC core_telltale_desc.c FAMILY dinghy LICENSE GPL-3.0-only
             CREDITS "TELLTALE by jaak-stjaaques, written with Claude (Anthropic): an Aeolian harp, the wind plays the strings. Built on Dinghy by zvenson (the wiring platform.c, the host mode, the MIDI clock, MIDI, mirror and backup kit), over Felucca's platform by Leo Kuroshita (Hügelton Instruments), with SLOOP's changes by isod89. GPL-3.0-only. The fonts: IBM Plex Mono and Terminus, SIL Open Font License 1.1. The screen mirror by Patrick F. Kellogg, MIT. The full notices: LICENSING.md."
             CREDITS_FILES ${_tt}/assets/fonts/IBMPlexMono-OFL.txt ${_tt}/assets/fonts/Terminus-LICENSE.txt
             NO_GEN VERSION ${_tt_ver} DEFINES APP_VER="${_tt_ver}"
             INCLUDES ${_tt}/firmware/src ${_tt}/firmware/gen ${_tt}/firmware/hal ${CMAKE_CURRENT_LIST_DIR}
             FLAGS "-Dsection(x)=aligned(4)" "-ivfsoverlay" "${_tt_vfs}")
if(TARGET core_telltale_obj)
    # (the overlaid host.c is not in the compiler's dependency list under its real name)
    set_property(SOURCE ${CMAKE_CURRENT_LIST_DIR}/core_telltale.c APPEND PROPERTY OBJECT_DEPENDS
                 ${CMAKE_CURRENT_LIST_DIR}/telltale_host.c ${_tt_vfs})
endif()
dinghy_core(telltale core_telltale.c)
# the .rfm1 (cmake/FM1Rfm1.cmake: -DFM1_RFM1=ON; FM1VST docs/RFM1.md): the main loop on the coroutine, so Asyncify.
# rd1: the knob rows as drawn, live labels (core_telltale.c, common/rd_cols.h). The licence texts: its GPL, its
# LICENSING.md, the fonts' OFL and the screen mirror's MIT; Emscripten's and musl's are added by fm1_add_rfm1.
# rfm1_run plays its chord (a chord retunes the harp; the wind plays it)
fm1_add_rfm1(telltale WANTS rd1
             AUTHORS "jaak-stjaaques"
             LICENSE_FILES "GPL-3.0-only ({name})=LICENSE" "LICENSING.md ({name})=LICENSING.md"
                           "OFL-1.1 (IBM Plex Mono in {name})=assets/fonts/IBMPlexMono-OFL.txt"
                           "OFL-1.1 (the Terminus font in {name})=assets/fonts/Terminus-LICENSE.txt"
                           "MIT (the screen mirror in {name})=firmware/src/screen_mirror/LICENSE")
