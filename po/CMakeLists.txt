# Compiles the translations of KFenetre's own texts (po/<language>/kfenetre.po) and installs them where KI18n looks for them.
#   cmake -S po -B build/po -G Ninja -DCMAKE_PREFIX_PATH=C:/CraftRoot -DCMAKE_INSTALL_PREFIX=C:/CraftRoot
#   cmake --build build/po
#   cmake --install build/po
# To update the .po files after changing a text: python tools/update-translations.py
cmake_minimum_required(VERSION 3.22)
project(kfenetre-translations LANGUAGES NONE)
find_package(Gettext REQUIRED)

# Same folder as KDE_INSTALL_LOCALEDIR on Windows
set(KFENETRE_LOCALE_DIR "bin/data/locale" CACHE STRING "Folder of the catalogs, below the install prefix")

# One .po file per language holds all texts, but KI18n looks up each text in the catalog of its domain:
# "kfenetre", the default domain of each widget, and the domains of the KDE widgets that ours take texts from.
# Those KDE packages (plasma-pa, powerdevil, plasma-nm, bluedevil and ksystemstats) are not in the package, so nothing is overwritten.
set(domains
    kfenetre
    plasma_applet_org.kfenetre.battery
    plasma_applet_org.kfenetre.bluetooth
    plasma_applet_org.kfenetre.brightness
    plasma_applet_org.kfenetre.network
    plasma_applet_org.kfenetre.volume
    plasma_applet_org.kde.plasma.battery
    plasma_applet_org.kde.plasma.bluetooth
    plasma_applet_org.kde.plasma.brightness
    plasma_applet_org.kde.plasma.networkmanagement
    plasma_applet_org.kde.plasma.volume
    ksystemstats_plugins
)

file(GLOB po_files RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*/kfenetre.po")
set(mo_files)
foreach(po_file IN LISTS po_files)
    get_filename_component(language "${po_file}" DIRECTORY)
    set(mo_file "${CMAKE_CURRENT_BINARY_DIR}/kfenetre-${language}.mo")
    add_custom_command(OUTPUT "${mo_file}"
        COMMAND "${GETTEXT_MSGFMT_EXECUTABLE}" -o "${mo_file}" "${CMAKE_CURRENT_SOURCE_DIR}/${po_file}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${po_file}"
        VERBATIM
    )
    list(APPEND mo_files "${mo_file}")
    foreach(domain IN LISTS domains)
        install(FILES "${mo_file}" DESTINATION "${KFENETRE_LOCALE_DIR}/${language}/LC_MESSAGES" RENAME "${domain}.mo")
    endforeach()
endforeach()
add_custom_target(translations ALL DEPENDS ${mo_files})
