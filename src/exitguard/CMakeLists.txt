# kfenetre-exit.dll: ends a KDE program that has finished before Windows destroys its libraries. See exitguard.cpp.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.20)
    project(kfenetre-exit LANGUAGES CXX)
endif()

add_library(kfenetre-exit MODULE exitguard.cpp)
if(COMMAND kfenetre_target_defaults)
    kfenetre_target_defaults(kfenetre-exit)
endif()
