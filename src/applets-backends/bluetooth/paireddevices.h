/*
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/
#pragma once

#include <string>
#include <vector>

// The paired Bluetooth devices, in plain C++: the C++/WinRT headers stay in paireddevices.cpp.
struct PairedDevice {
    std::wstring id;
    std::wstring name;
    std::wstring address; // only used to recognise a device that is paired both as classic and as low energy
    bool connected = false;
    int majorClass = -1; // Bluetooth class of device, classic devices only
    int minorClass = -1;
    int appearance = -1; // GATT appearance, low energy devices only
};

// Can block for some seconds. Always call it from the same thread, after WinRtRadio::initThread().
std::vector<PairedDevice> readPairedDevices();

// Call when Bluetooth goes off: Windows then drops the device objects this file keeps.
void forgetPairedDevices();
