# SPDX-License-Identifier: GPL-2.0-or-later
# Reads and changes Night light of Windows. The four files are the same as in patch 0061
# (plasma-workspace, kcms/nightlight/windows): change both. Here they are compiled for the test.
add_library(KFenetreNightLight STATIC
    nightlightcontrol.cpp
    nightlightrecord.cpp
)
add_library(KFenetre::NightLight ALIAS KFenetreNightLight)
target_include_directories(KFenetreNightLight PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
kfenetre_target_defaults(KFenetreNightLight)
