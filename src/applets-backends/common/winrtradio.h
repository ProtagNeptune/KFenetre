/*
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL
*/
#pragma once

// The Wi-Fi and Bluetooth switches of Windows, in plain C++: the C++/WinRT headers stay in winrtradio.cpp and never meet
// Qt's. Every function can block for some seconds, so call them from a worker thread only.
namespace WinRtRadio
{
enum class Kind {
    WiFi,
    Bluetooth,
};

enum class State {
    Missing, // no adapter, or it is disabled in Device Manager
    On,
    Off, // switched off in software (quick settings, airplane mode)
    HardwareOff, // physical switch
};

// Puts the calling thread in the multi-threaded apartment. Call once per thread, before anything that uses WinRT.
void initThread();

State radioState(Kind kind);
// Returns false if Windows refused or there is no such radio.
bool setRadioState(Kind kind, bool on);
}
