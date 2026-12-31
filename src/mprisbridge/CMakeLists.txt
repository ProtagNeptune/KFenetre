# kfenetre-mprisbridge: Windows media sessions (GlobalSystemMediaTransportControlsSessionManager) published as
# MPRIS2 players on the session D-Bus, for Plasma's media controller and task manager.
# C++/WinRT comes with the Windows SDK; C++20 makes it use <coroutine>.
cmake_minimum_required(VERSION 3.16)
project(kfenetre-mprisbridge CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/KFenetreIcon.cmake)
find_package(Qt6 REQUIRED COMPONENTS Core DBus)
add_executable(kfenetre-mprisbridge WIN32 main.cpp mprisbridge.cpp mprisbridge.h)
target_compile_definitions(kfenetre-mprisbridge PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS)
target_link_libraries(kfenetre-mprisbridge PRIVATE Qt6::Core Qt6::DBus windowsapp)
kfenetre_add_icon(kfenetre-mprisbridge "${CMAKE_CURRENT_SOURCE_DIR}/../../assets/kfenetre.ico" "KFenetre media control")
install(TARGETS kfenetre-mprisbridge RUNTIME DESTINATION bin)
