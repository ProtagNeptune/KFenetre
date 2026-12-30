/*
    SPDX-FileCopyrightText: 2026 Plasma Windows contributors
    SPDX-FileCopyrightText: 2026 KFenetre contributors
    SPDX-License-Identifier: LGPL-2.1-only OR LGPL-3.0-only OR LicenseRef-KDE-Accepted-LGPL

    Adapted from windowsnetplugin/winrtradio.cpp of the MKKrisz plasma-windows project.
*/
#include "paireddevices.h"

#include <windows.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Bluetooth.h>
#include <winrt/Windows.Devices.Enumeration.h>

#include <chrono>
#include <cstdint>
#include <cwctype>
#include <map>
#include <utility>

using namespace winrt::Windows::Devices::Bluetooth;
using namespace winrt::Windows::Devices::Enumeration;
using winrt::hstring;
using winrt::Windows::Foundation::AsyncStatus;
using winrt::Windows::Foundation::IInspectable;
using winrt::Windows::Foundation::IReference;
using winrt::Windows::Foundation::Collections::IMapView;

namespace
{
// Waits for a limited time: opening a device that is out of range can take about a minute.
template<typename Operation>
auto waitFor(const Operation &operation, std::chrono::milliseconds timeout) -> decltype(operation.GetResults())
{
    if (operation.wait_for(timeout) != AsyncStatus::Completed) {
        operation.Cancel();
        return nullptr;
    }
    return operation.GetResults();
}

// Device objects keep their connection state up to date by themselves, so they are created once and kept.
struct DeviceCache {
    std::map<std::wstring, BluetoothDevice> classic;
    std::map<std::wstring, BluetoothLEDevice> lowEnergy;
    // Devices that could not be opened; tried again after two minutes.
    std::map<std::wstring, std::chrono::steady_clock::time_point> failed;
};

DeviceCache &cache()
{
    // Never destroyed: at exit, COM is gone before static objects are.
    static auto *const instance = new DeviceCache;
    return *instance;
}

IInspectable property(const IMapView<hstring, IInspectable> &properties, const wchar_t *key)
{
    return properties.HasKey(key) ? properties.Lookup(key) : IInspectable(nullptr);
}

int intProperty(const IMapView<hstring, IInspectable> &properties, const wchar_t *key)
{
    const IInspectable value = property(properties, key);
    if (!value) {
        return -1;
    }
    if (const auto number = value.try_as<IReference<uint16_t>>()) {
        return int(number.Value());
    }
    if (const auto number = value.try_as<IReference<uint32_t>>()) {
        return int(number.Value());
    }
    if (const auto number = value.try_as<IReference<uint8_t>>()) {
        return int(number.Value());
    }
    if (const auto number = value.try_as<IReference<int32_t>>()) {
        return int(number.Value());
    }
    return -1;
}

bool boolProperty(const IMapView<hstring, IInspectable> &properties, const wchar_t *key)
{
    const IInspectable value = property(properties, key);
    if (!value) {
        return false;
    }
    const auto boolean = value.try_as<IReference<bool>>();
    return boolean && boolean.Value();
}

std::wstring addressProperty(const IMapView<hstring, IInspectable> &properties)
{
    std::wstring address;
    if (const IInspectable value = property(properties, L"System.Devices.Aep.DeviceAddress")) {
        if (const auto text = value.try_as<IReference<hstring>>()) {
            address = std::wstring(text.Value());
        }
    }
    for (wchar_t &c : address) {
        c = c == L'-' ? L':' : wchar_t(std::towlower(c));
    }
    return address;
}

DeviceInformationCollection findPaired(const wchar_t *protocol, std::vector<hstring> properties)
{
    const std::wstring filter = std::wstring(L"System.Devices.Aep.ProtocolId:=\"") + protocol
        + L"\" AND System.Devices.Aep.IsPaired:=System.StructuredQueryType.Boolean#True";
    properties.push_back(L"System.Devices.Aep.IsConnected");
    properties.push_back(L"System.Devices.Aep.DeviceAddress");
    return waitFor(DeviceInformation::FindAllAsync(filter,
                                                   winrt::single_threaded_vector<hstring>(std::move(properties)),
                                                   DeviceInformationKind::AssociationEndpoint),
                   std::chrono::milliseconds(5000));
}

template<typename Device>
bool isConnected(std::map<std::wstring, Device> &known, const std::wstring &id)
{
    auto it = known.find(id);
    if (it == known.end()) {
        auto &failed = cache().failed;
        const auto now = std::chrono::steady_clock::now();
        const auto failure = failed.find(id);
        if (failure != failed.end() && now - failure->second < std::chrono::minutes(2)) {
            return false;
        }
        Device device{nullptr};
        try {
            device = waitFor(Device::FromIdAsync(id), std::chrono::milliseconds(1500));
        } catch (const winrt::hresult_error &) {
        }
        if (!device) {
            failed[id] = std::chrono::steady_clock::now();
            return false;
        }
        it = known.emplace(id, device).first;
    }
    try {
        return it->second.ConnectionStatus() == BluetoothConnectionStatus::Connected;
    } catch (const winrt::hresult_error &) {
        known.erase(it);
        return false;
    }
}

void add(std::vector<PairedDevice> &devices, const DeviceInformation &info, bool lowEnergy)
{
    const auto properties = info.Properties();
    PairedDevice device;
    device.id = std::wstring(info.Id());
    device.name = std::wstring(info.Name());
    if (device.name.empty()) {
        return;
    }
    device.address = addressProperty(properties);
    // The property can be minutes behind; the device object is not.
    device.connected = lowEnergy ? isConnected(cache().lowEnergy, device.id) : isConnected(cache().classic, device.id);
    device.connected = device.connected || boolProperty(properties, L"System.Devices.Aep.IsConnected");
    if (lowEnergy) {
        device.appearance = intProperty(properties, L"System.Devices.Aep.Bluetooth.Le.Appearance");
    } else {
        device.majorClass = intProperty(properties, L"System.Devices.Aep.Bluetooth.Cod.Major");
        device.minorClass = intProperty(properties, L"System.Devices.Aep.Bluetooth.Cod.Minor");
    }

    // Most headphones are paired twice, once per protocol. Show them once.
    if (!device.address.empty()) {
        for (PairedDevice &other : devices) {
            if (other.address == device.address) {
                other.connected = other.connected || device.connected;
                if (other.appearance < 0) {
                    other.appearance = device.appearance;
                }
                return;
            }
        }
    }
    devices.push_back(std::move(device));
}

void addAll(std::vector<PairedDevice> &devices, const wchar_t *protocol, std::vector<hstring> properties, bool lowEnergy)
{
    try {
        if (const DeviceInformationCollection found = findPaired(protocol, std::move(properties))) {
            for (const DeviceInformation &info : found) {
                add(devices, info, lowEnergy);
            }
        }
    } catch (const winrt::hresult_error &) {
        // No Bluetooth, or it was just switched off.
    }
}
}

std::vector<PairedDevice> readPairedDevices()
{
    std::vector<PairedDevice> devices;
    addAll(devices,
           L"{e0cbf06c-cd8b-4647-bb8a-263b43f0f974}",
           {L"System.Devices.Aep.Bluetooth.Cod.Major", L"System.Devices.Aep.Bluetooth.Cod.Minor"},
           false);
    addAll(devices, L"{bb7bb05e-5972-42b5-94fc-76eaa7084d49}", {L"System.Devices.Aep.Bluetooth.Le.Appearance"}, true);
    return devices;
}

void forgetPairedDevices()
{
    cache().classic.clear();
    cache().lowEnergy.clear();
    cache().failed.clear();
}
