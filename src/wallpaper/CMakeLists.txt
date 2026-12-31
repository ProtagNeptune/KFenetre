# "Same as Windows": a Plasma wallpaper type that shows the wallpaper chosen in Windows on every screen.
# A small QML module reads and follows the Windows settings, and the wallpaper package draws the image.
# Build after libplasma is installed in the Craft root.
cmake_minimum_required(VERSION 3.22)
project(kfenetre-wallpaper VERSION 1.0 LANGUAGES CXX)
if(NOT WIN32)
    message(FATAL_ERROR "this wallpaper type uses Windows APIs")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
# before Qt: Qt sets the CMake folders, and then the data would go to share instead of bin/data
include(KDEInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Qml Quick)
include(KDECMakeSettings)
include(ECMQmlModule)
find_package(KF6Package REQUIRED)

ecm_add_qml_module(kfenetrewallpaper URI "org.kfenetre.wallpaper" VERSION 1.0 GENERATE_PLUGIN_SOURCE)
target_sources(kfenetrewallpaper PRIVATE windowswallpaper.cpp windowswallpaper.h)
target_compile_definitions(kfenetrewallpaper PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS)
target_link_libraries(kfenetrewallpaper PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick ole32 advapi32 user32)
ecm_finalize_qml_module(kfenetrewallpaper DESTINATION ${KDE_INSTALL_QMLDIR})

kpackage_install_package(package org.kfenetre.windowswallpaper wallpapers plasma)
