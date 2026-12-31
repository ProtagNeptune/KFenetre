# kfenetre-sysstats: the org.kde.ksystemstats1 D-Bus service (sensors of Plasma's system monitor widgets) with data
# from Windows. It uses the SensorInfo and SensorData types of libksysguard, so that both sides agree on the D-Bus types.
cmake_minimum_required(VERSION 3.16)
project(kfenetre-sysstats CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
find_package(Qt6 REQUIRED COMPONENTS Core Gui DBus Qml)
find_package(KSysGuard REQUIRED CONFIG)
find_package(KF6I18n REQUIRED)
add_executable(kfenetre-sysstats WIN32 main.cpp sysstats.cpp sysstats.h)
target_compile_definitions(kfenetre-sysstats PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(kfenetre-sysstats PRIVATE Qt6::Core Qt6::DBus KSysGuard::Formatter KSysGuard::SystemStats KF6::I18n iphlpapi powrprof)
install(TARGETS kfenetre-sysstats RUNTIME DESTINATION bin)
