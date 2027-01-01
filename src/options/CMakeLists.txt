# kfenetre-options: a small window for the mode, the start at sign-in, the notifications of Windows, its theme and the
# window manager.
cmake_minimum_required(VERSION 3.16)
project(kfenetre-options CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/KFenetreIcon.cmake)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets)
find_package(KF6I18n REQUIRED)
add_executable(kfenetre-options WIN32
    main.cpp
    optionsdialog.cpp optionsdialog.h
    ../core/toastrules.cpp ../core/toastrules.h ../core/toastconfig_win.h ../core/sessionconfig_win.h ../core/themepolicy.h
    options.qrc
)
# the icon of the .exe (Explorer, Start Menu, taskbar); the window icon is in options.qrc
kfenetre_add_icon(kfenetre-options "${CMAKE_CURRENT_SOURCE_DIR}/../../assets/kfenetre-options.ico" "KFenetre options")
target_include_directories(kfenetre-options PRIVATE ../core)
target_compile_definitions(kfenetre-options PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS "TRANSLATION_DOMAIN=\"kfenetre\"")
target_link_libraries(kfenetre-options PRIVATE Qt6::Core Qt6::Gui Qt6::Widgets KF6::I18n user32)
install(TARGETS kfenetre-options RUNTIME DESTINATION bin)
