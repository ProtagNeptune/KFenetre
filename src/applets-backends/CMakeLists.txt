# KFenetre system tray widgets backed by Windows: volume, battery, network, Bluetooth and brightness.
# Each widget is one plugin (plugins\plasma\applets\org.kfenetre.<name>.dll) with its QML and C++ inside, so a problem in
# one of them never affects the others. Build after libplasma is installed in the Craft root; see README.md.
cmake_minimum_required(VERSION 3.22)
project(kfenetre-applets VERSION 1.0 LANGUAGES CXX)
if(NOT WIN32)
    message(FATAL_ERROR "the KFenetre tray widgets use Windows APIs")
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
# What Plasma::Plasma links publicly, looked up here so that a missing find_dependency cannot break the configure step.
find_package(KF6Config REQUIRED)
find_package(KF6CoreAddons REQUIRED)
find_package(KF6Package REQUIRED)
find_package(KF6WindowSystem REQUIRED)
find_package(KF6KirigamiPlatform REQUIRED)
find_package(Plasma REQUIRED)

set(KFENETRE_APPLETS "volume;battery;network;bluetooth;brightness" CACHE STRING "Widgets to build")

# Settings shared by every widget target.
function(kfenetre_setup_applet target)
    target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/common")
    target_compile_definitions(${target} PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS)
    target_link_libraries(${target} PRIVATE Qt6::Core Qt6::Gui Qt6::Qml ${ARGN})
endfunction()

foreach(applet IN LISTS KFENETRE_APPLETS)
    add_subdirectory(${applet})
endforeach()
