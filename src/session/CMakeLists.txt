# Platform-neutral session logic (state machines, option parsing).
add_library(KFenetreSessionCore STATIC
    watchdogpolicy.cpp
    sessionoptions.cpp
    shellprocesses.cpp
    sessionmessages.cpp
)
add_library(KFenetre::SessionCore ALIAS KFenetreSessionCore)
target_include_directories(KFenetreSessionCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
kfenetre_target_defaults(KFenetreSessionCore)

# Win32 launcher/watchdog (plain Win32, no Qt, so it survives whatever breaks the shell).
if(WIN32 AND KFENETRE_BUILD_EXPLORER)
    add_executable(kfenetre-session WIN32 main_win.cpp launchershell_win.cpp)
    target_link_libraries(kfenetre-session PRIVATE KFenetre::SessionCore KFenetre::Core KFenetre::Explorer user32 shell32 advapi32 dwmapi ole32 userenv)
    target_compile_definitions(kfenetre-session PRIVATE UNICODE _UNICODE)
    kfenetre_target_defaults(kfenetre-session)
    kfenetre_add_icon(kfenetre-session "${PROJECT_SOURCE_DIR}/assets/kfenetre.ico" "KFenetre")
    install(TARGETS kfenetre-session RUNTIME DESTINATION bin)
    # The texts of its message boxes in all languages (made by tools/update-translations.py), read with plain Win32 calls
    install(FILES "${PROJECT_SOURCE_DIR}/po/session-messages.txt" DESTINATION bin/data/kfenetre)
endif()
