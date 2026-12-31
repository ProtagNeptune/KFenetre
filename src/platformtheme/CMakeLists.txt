# SPDX-License-Identifier: GPL-2.0-or-later
cmake_minimum_required(VERSION 3.22)
project(kfenetre-platformtheme LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "The KFenetre platform theme needs Qt's Windows platform plugin.")
endif()

# QPA is private. Build and ship this module with the same Qt as qwindows.dll.
find_package(Qt6 6.12.1 EXACT CONFIG REQUIRED COMPONENTS DBus Gui QuickControls2)
find_package(Qt6GuiPrivate 6.12.1 EXACT CONFIG REQUIRED)
find_package(KF6Config 6.33 CONFIG REQUIRED)
find_package(KF6ColorScheme 6.33 CONFIG REQUIRED)

add_library(kfenetre-platformtheme MODULE windowsplatformtheme.cpp kfenetre.json)
set_target_properties(kfenetre-platformtheme PROPERTIES AUTOMOC ON)
target_compile_features(kfenetre-platformtheme PRIVATE cxx_std_20)
target_compile_definitions(kfenetre-platformtheme PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(kfenetre-platformtheme PRIVATE Qt6::DBus Qt6::GuiPrivate Qt6::QuickControls2 KF6::ConfigCore KF6::ColorScheme dwmapi)
install(TARGETS kfenetre-platformtheme DESTINATION plugins/kfenetre-apps/platformthemes)
