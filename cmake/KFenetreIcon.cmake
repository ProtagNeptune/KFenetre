# SPDX-License-Identifier: GPL-2.0-or-later
# kfenetre_add_icon(<target> <icon.ico>): embeds the icon in the .exe of <target> (Windows only).
# Without Windows or without the file, nothing happens, so other builds are not affected.
# Included after project(), at the top of a project: the resource compiler is enabled here, not in the function.
set(KFENETRE_CMAKE_DIR "${CMAKE_CURRENT_LIST_DIR}")
if(WIN32)
    enable_language(RC)
endif()

function(kfenetre_add_icon target icon)
    if(NOT WIN32 OR NOT EXISTS "${icon}")
        return()
    endif()
    set(KFENETRE_ICON_PATH "${icon}")
    configure_file("${KFENETRE_CMAKE_DIR}/app-icon.rc.in" "${CMAKE_CURRENT_BINARY_DIR}/${target}-icon.rc" @ONLY)
    target_sources(${target} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${target}-icon.rc")
endfunction()
