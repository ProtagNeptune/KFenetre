# The part of kfenetre-wm that needs neither Qt nor Windows. Here it is compiled for the test.
add_library(KFenetreWmCore STATIC ../tilelayout.cpp ../wobblymesh.cpp)
add_library(KFenetre::WmCore ALIAS KFenetreWmCore)
target_include_directories(KFenetreWmCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/..)
kfenetre_target_defaults(KFenetreWmCore)
