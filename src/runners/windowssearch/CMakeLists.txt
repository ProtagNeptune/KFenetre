# KRunner plugin that finds the user's files through the index of Windows Search, for Kickoff, Kicker and KRunner.
# Build after krunner and kio are installed in the Craft root.
cmake_minimum_required(VERSION 3.22)
project(kfenetre-windowssearch VERSION 1.0 LANGUAGES CXX)
if(NOT WIN32)
    message(FATAL_ERROR "this runner uses Windows Search")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(ECM 6.0 REQUIRED NO_MODULE)
list(APPEND CMAKE_MODULE_PATH ${ECM_MODULE_PATH})
# before Qt: Qt sets the CMake folders, and then the data would go to share instead of bin/data
include(KDEInstallDirs)
find_package(Qt6 REQUIRED COMPONENTS Core Gui)
include(KDECMakeSettings)
find_package(KF6CoreAddons REQUIRED)
find_package(KF6I18n REQUIRED)
find_package(KF6KIO REQUIRED)
find_package(KF6Runner REQUIRED)

kcoreaddons_add_plugin(krunner_windowssearch
    SOURCES windowssearchrunner.cpp windowssearchrunner.h searchindex.cpp searchindex.h
    INSTALL_NAMESPACE "kf6/krunner")
# The one translated string is also in KDE's "Recent Files" runner, so its translations are used.
target_compile_definitions(krunner_windowssearch PRIVATE
    UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS "TRANSLATION_DOMAIN=\"plasma_runner_recentdocuments\"")
target_link_libraries(krunner_windowssearch PRIVATE
    Qt6::Core Qt6::Gui KF6::CoreAddons KF6::I18n KF6::KIOGui KF6::Runner ole32 oleaut32 uuid advapi32 shlwapi)
