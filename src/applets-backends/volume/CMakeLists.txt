plasma_add_applet(org.kfenetre.volume
    QML_SOURCES
        qml/main.qml
        qml/AudioItem.qml
    CPP_SOURCES
        volumeworker.cpp volumeworker.h
        volumecontrol.cpp volumecontrol.h
    GENERATE_APPLET_CLASS
)
kfenetre_setup_applet(org.kfenetre.volume ole32 uuid shell32 shlwapi version)
