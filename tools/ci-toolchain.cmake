# SPDX-License-Identifier: GPL-2.0-or-later
# Settings for every CMake project in a test build on GitHub (see tools/ci-build.ps1). A release build does not use this file.
#
# sccache keeps the result of each compiled file, so that the next build only compiles what changed. It cannot do that when
# the debug information of many files goes into one PDB file. The package has no PDB files, so leave that information out.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "" CACHE STRING "")
# Projects that ask for a CMake older than 3.25, such as all of Plasma, ignore that. Give them CMake's own flags without /Zi.
# Before 3.15 the flags also choose the runtime library, so leave those projects alone. They keep the shared PDB file, which
# fails when sccache compiles several files at once, so they do not use sccache either.
if(CMAKE_MINIMUM_REQUIRED_VERSION VERSION_GREATER_EQUAL 3.15)
    set(CMAKE_C_FLAGS_RELWITHDEBINFO "/O2 /Ob1 /DNDEBUG" CACHE STRING "")
    set(CMAKE_CXX_FLAGS_RELWITHDEBINFO "/O2 /Ob1 /DNDEBUG" CACHE STRING "")
    if(DEFINED ENV{KFENETRE_SCCACHE})
        file(TO_CMAKE_PATH "$ENV{KFENETRE_SCCACHE}" _kfenetre_sccache)
        set(CMAKE_C_COMPILER_LAUNCHER "${_kfenetre_sccache}" CACHE STRING "")
        set(CMAKE_CXX_COMPILER_LAUNCHER "${_kfenetre_sccache}" CACHE STRING "")
    endif()
endif()
