plasma_add_applet(org.kfenetre.brightness
    QML_SOURCES
        qml/main.qml
    CPP_SOURCES
        brightnessworker.cpp brightnessworker.h
        brightnesscontrol.cpp brightnesscontrol.h
    GENERATE_APPLET_CLASS
)
kfenetre_setup_applet(org.kfenetre.brightness dxva2 wbemuuid ole32 oleaut32 user32)
