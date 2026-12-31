# kfenetre-toastmirror: the notifications of Windows programs (UserNotificationListener) shown in Plasma through
# org.freedesktop.Notifications. Off by default, see "kfenetre-ctl notifications".
# C++/WinRT comes with the Windows SDK; C++20 makes it use <coroutine>.
cmake_minimum_required(VERSION 3.16)
project(kfenetre-toastmirror CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/KFenetreIcon.cmake)
find_package(Qt6 REQUIRED COMPONENTS Core Gui DBus)
find_package(KF6I18n REQUIRED)
add_executable(kfenetre-toastmirror WIN32
    main.cpp
    toastmirror.cpp toastmirror.h
    ../core/toastrules.cpp ../core/toastrules.h ../core/toastconfig_win.h
)
target_include_directories(kfenetre-toastmirror PRIVATE ../core)
target_compile_definitions(kfenetre-toastmirror PRIVATE UNICODE _UNICODE NOMINMAX QT_NO_KEYWORDS "TRANSLATION_DOMAIN=\"kfenetre\"")
target_link_libraries(kfenetre-toastmirror PRIVATE Qt6::Core Qt6::Gui Qt6::DBus KF6::I18n windowsapp user32 shell32 ole32)
kfenetre_add_icon(kfenetre-toastmirror "${CMAKE_CURRENT_SOURCE_DIR}/../../assets/kfenetre.ico" "KFenetre notifications")
install(TARGETS kfenetre-toastmirror RUNTIME DESTINATION bin)
