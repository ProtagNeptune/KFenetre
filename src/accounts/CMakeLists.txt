# kfenetre-accounts: changes the accounts of this PC with administrator rights, for the Users page of System Settings.
add_executable(kfenetre-accounts WIN32 main_win.cpp kfenetre-accounts.manifest)
target_link_libraries(kfenetre-accounts PRIVATE advapi32 netapi32 ole32 shell32)
target_include_directories(kfenetre-accounts PRIVATE "${PROJECT_SOURCE_DIR}/src/core") # headers only, see the runtime below
target_compile_definitions(kfenetre-accounts PRIVATE UNICODE _UNICODE)
# It runs as administrator from a folder that the user can write to, so it must not load a library from there:
# the C++ runtime is inside the program, and everything else comes from System32.
set_target_properties(kfenetre-accounts PROPERTIES MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(MSVC)
    target_link_options(kfenetre-accounts PRIVATE /DEPENDENTLOADFLAG:0x800 "/MANIFESTUAC:level='requireAdministrator' uiAccess='false'")
endif()
kfenetre_target_defaults(kfenetre-accounts)
kfenetre_add_icon(kfenetre-accounts "${PROJECT_SOURCE_DIR}/assets/kfenetre-options.ico" "KFenetre user accounts")
install(TARGETS kfenetre-accounts RUNTIME DESTINATION bin)
