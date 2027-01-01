# kfenetre-wm: window tiling, window shortcuts and wobbly windows. geometry.h, quicktiles.h, tilelayout.cpp and wobblymesh.cpp need
# neither Qt nor Windows and are tested by tests/test_tiles.cpp and tests/test_wobblymesh.cpp.
cmake_minimum_required(VERSION 3.16)
project(kfenetre-wm CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/KFenetreIcon.cmake)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets DBus)
find_package(KF6Config REQUIRED)
find_package(KF6GlobalAccel REQUIRED)
find_package(KF6I18n REQUIRED)
add_executable(kfenetre-wm WIN32
    main.cpp
    geometry.h
    layoutstore.cpp layoutstore.h
    livepicture_win.cpp livepicture_win.h
    outline.cpp outline.h
    quicktiles.h
    shortcuts.cpp shortcuts.h
    tileeditor.cpp tileeditor.h
    tilelayout.cpp tilelayout.h
    window_win.cpp window_win.h
    windowmanager.cpp windowmanager.h
    wobblymesh.cpp wobblymesh.h
    wobbler_win.cpp wobbler_win.h
)
target_include_directories(kfenetre-wm PRIVATE ../core)
target_compile_definitions(kfenetre-wm PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS "TRANSLATION_DOMAIN=\"kfenetre\"")
target_compile_options(kfenetre-wm PRIVATE /W4 /permissive- /utf-8)
target_link_libraries(kfenetre-wm PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets Qt6::DBus KF6::ConfigCore KF6::GlobalAccel KF6::I18n user32 dwmapi dcomp d3d11 dxguid ole32)
kfenetre_add_icon(kfenetre-wm "${CMAKE_CURRENT_SOURCE_DIR}/../../assets/kfenetre.ico" "KFenetre window manager")
install(TARGETS kfenetre-wm RUNTIME DESTINATION bin)
