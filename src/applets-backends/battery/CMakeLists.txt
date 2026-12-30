plasma_add_applet(org.kfenetre.battery
    QML_SOURCES
        qml/main.qml
    CPP_SOURCES
        batteryworker.cpp batteryworker.h
        batterycontrol.cpp batterycontrol.h
    GENERATE_APPLET_CLASS
)
kfenetre_setup_applet(org.kfenetre.battery powrprof setupapi)
