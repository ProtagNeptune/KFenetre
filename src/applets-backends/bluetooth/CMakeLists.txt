plasma_add_applet(org.kfenetre.bluetooth
    QML_SOURCES
        qml/main.qml
    CPP_SOURCES
        ../common/winrtradio.cpp
        paireddevices.cpp paireddevices.h
        bluetoothworker.cpp bluetoothworker.h
        bluetoothcontrol.cpp bluetoothcontrol.h
    GENERATE_APPLET_CLASS
)
kfenetre_setup_applet(org.kfenetre.bluetooth windowsapp ole32)
