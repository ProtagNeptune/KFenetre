// SPDX-License-Identifier: GPL-2.0-or-later
#include "toastrules.h"

#include <algorithm>
#include <utility>

namespace kfenetre
{

namespace
{
constexpr std::int64_t maxAge = 2LL * 60 * 10000000; // 2 minutes in units of 100 ns

std::wstring lower(std::wstring s)
{
    for (wchar_t &c : s) {
        if (c >= L'A' && c <= L'Z') {
            c = static_cast<wchar_t>(c - L'A' + L'a');
        } else if (c == L'/') {
            c = L'\\';
        }
    }
    return s;
}

std::wstring trimmed(const std::wstring &s)
{
    const std::size_t first = s.find_first_not_of(L" \t");
    if (first == std::wstring::npos) {
        return {};
    }
    return s.substr(first, s.find_last_not_of(L" \t") - first + 1);
}
} // namespace

std::vector<std::wstring> splitPrograms(const std::wstring &list)
{
    std::vector<std::wstring> out;
    std::size_t start = 0;
    while (start <= list.size()) {
        const std::size_t end = std::min(list.find(L'|', start), list.size());
        std::wstring name = trimmed(list.substr(start, end - start));
        if (!name.empty()) {
            out.push_back(std::move(name));
        }
        start = end + 1;
    }
    return out;
}

std::wstring joinPrograms(const std::vector<std::wstring> &programs)
{
    std::wstring out;
    for (const std::wstring &p : programs) {
        if (!out.empty()) {
            out += L'|';
        }
        out += p;
    }
    return out;
}

bool isExcludedProgram(const std::vector<std::wstring> &excluded, const std::wstring &appId, const std::wstring &name)
{
    const std::wstring id = lower(appId);
    const std::wstring family = id.substr(0, id.find(L'!'));
    const std::wstring shown = lower(trimmed(name));
    return std::any_of(excluded.begin(), excluded.end(), [&](const std::wstring &e) {
        const std::wstring x = lower(e);
        return !x.empty() && (x == id || x == family || x == shown);
    });
}

bool isKdeProgram(const std::wstring &appId, const std::wstring &runtimeBin, const std::function<bool(const std::wstring &)> &fileExists)
{
    const std::wstring id = lower(appId);
    std::wstring bin = lower(runtimeBin);
    while (!bin.empty() && bin.back() == L'\\') {
        bin.pop_back();
    }
    if (id.empty()) {
        return false;
    }
    if (id.rfind(L"org.kde.", 0) == 0) {
        return true;
    }
    if (bin.empty()) {
        return false;
    }
    if (id.size() > bin.size() && id.compare(0, bin.size(), bin) == 0 && id[bin.size()] == L'\\') {
        return true;
    }
    // "dolphin" -> <runtime>\bin\dolphin.exe
    const bool plainName = std::all_of(id.begin(), id.end(), [](wchar_t c) {
        return (c >= L'a' && c <= L'z') || (c >= L'0' && c <= L'9') || c == L'-' || c == L'_';
    });
    return plainName && fileExists(runtimeBin + L"\\" + appId + L".exe");
}

bool isSafeAppId(const std::wstring &appId)
{
    // a backslash before the closing quote would escape it
    return !appId.empty() && appId.size() < 1024 && appId.back() != L'\\' && std::none_of(appId.begin(), appId.end(), [](wchar_t c) {
        return c == L'"' || c < L' ';
    });
}

ToastLedger::Changes ToastLedger::update(const std::vector<Toast> &current, std::int64_t now, bool serverPresent)
{
    Changes changes;
    std::set<std::uint32_t> known;
    for (const Toast &t : current) {
        if (m_first || m_known.count(t.id) || now - t.created > maxAge) {
            known.insert(t.id);
        } else if (!serverPresent) {
            changes.waiting = true;
        } else if (known.insert(t.id).second) {
            changes.added.push_back(t.id);
        }
    }
    for (const std::uint32_t id : m_known) {
        if (!known.count(id)) {
            changes.removed.push_back(id);
        }
    }
    m_known = std::move(known);
    m_first = false;
    return changes;
}

void ToastLedger::reset()
{
    m_known.clear();
    m_first = true;
}

} // namespace kfenetre
