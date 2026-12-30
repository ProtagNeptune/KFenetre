# System tray widgets for Windows

Plasma widgets for volume, battery and power mode, networks, Bluetooth and screen brightness. They use Windows APIs only and need no administrator rights.

| Folder | Windows APIs |
| --- | --- |
| `volume` | Core Audio |
| `battery` | Power status, battery driver, power modes, power requests |
| `network` | WLAN API, `Windows.Networking.Connectivity`, `Windows.Devices.Radios` |
| `bluetooth` | `Windows.Devices.Radios`, `Windows.Devices.Enumeration`, `Windows.Devices.Bluetooth` |
| `brightness` | WMI for the built-in screen, DDC/CI for external ones |

Each widget is one plugin, `plugins\plasma\applets\org.kfenetre.<name>.dll`. Its `*worker` class makes every slow Windows call on its own thread. Its `*control` class holds the result for QML.

Network and device names stay in memory. Nothing is written to disk or to a log. The network widget never asks for a password: it connects to networks that Windows has saved and opens the Windows settings for the others.

## Build

Build after libplasma is installed in the Craft root:

```powershell
cmake -S src\applets-backends -B build\applets-backends -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH=C:\CraftRoot -DCMAKE_INSTALL_PREFIX=C:\CraftRoot -DKDE_INSTALL_USE_QT_SYS_PATHS=ON
cmake --build build\applets-backends
cmake --install build\applets-backends
```

`-DKFENETRE_APPLETS="volume;battery"` builds only the widgets named.

## Credits

The layout follows the widgets of plasma-pa, powerdevil, plasma-nm and bluedevil by the KDE community. Parts of the Windows code come from the plasma-windows fork by MKKrisz and from Plasma-in-Win11 by xXKuroiKenshiXx. Each file names its source and license.
