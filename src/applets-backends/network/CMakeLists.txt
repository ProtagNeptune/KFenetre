plasma_add_applet(org.kfenetre.network
    QML_SOURCES
        qml/main.qml
        qml/NetworkItem.qml
    CPP_SOURCES
        ../common/winrtradio.cpp
        connectionprofiles.cpp connectionprofiles.h
        networkworker.cpp networkworker.h
        networkcontrol.cpp networkcontrol.h
    GENERATE_APPLET_CLASS
)
kfenetre_setup_applet(org.kfenetre.network wlanapi windowsapp ole32)
