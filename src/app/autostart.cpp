#include "app/autostart.h"
#include <windows.h>

namespace {
constexpr wchar_t NAME[] = L"Cottontune";
constexpr const wchar_t* OLD_NAMES[] = {L"Cottontone", L"Krantu Voice"};
std::wstring list(const AutoStart& a) { return a.key + L"\\Run"; }
std::wstring switched_off(const AutoStart& a) { return a.key + L"\\Explorer\\StartupApproved\\Run"; }       // Task Manager's own list
bool is_off(const AutoStart& a, const wchar_t* name) {
    BYTE state[12]{};
    DWORD bytes = sizeof state;
    return !RegGetValueW(HKEY_CURRENT_USER, switched_off(a).c_str(), name, RRF_RT_REG_BINARY, nullptr, state, &bytes) && state[0] & 1;
}
}

bool AutoStart::on() const {
    if (command.empty()) return false;
    std::wstring now(command.size() + 2, 0);     // anything longer is not ours
    DWORD bytes = DWORD(now.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, list(*this).c_str(), NAME, RRF_RT_REG_SZ, nullptr, now.data(), &bytes)) return false;
    if (now.c_str() != command) return false;
    return !is_off(*this, NAME);
}
bool AutoStart::set(bool want) const {
    if (command.empty()) return false;
    const auto gone = [&](const std::wstring& where) {
        const LSTATUS e = RegDeleteKeyValueW(HKEY_CURRENT_USER, where.c_str(), NAME);
        return !e || e == ERROR_FILE_NOT_FOUND;
    };
    if (!want) return gone(list(*this));
    return gone(switched_off(*this)) &&
           !RegSetKeyValueW(HKEY_CURRENT_USER, list(*this).c_str(), NAME, REG_SZ, command.c_str(), DWORD((command.size() + 1) * sizeof(wchar_t)));
}
void AutoStart::bring_along() const {
    if (command.empty()) return;
    for (const wchar_t* old : OLD_NAMES) {
        if (RegGetValueW(HKEY_CURRENT_USER, list(*this).c_str(), old, RRF_RT_ANY, nullptr, nullptr, nullptr)) continue;
        if (!is_off(*this, old) && !set(true)) continue;
        RegDeleteKeyValueW(HKEY_CURRENT_USER, list(*this).c_str(), old);
        RegDeleteKeyValueW(HKEY_CURRENT_USER, switched_off(*this).c_str(), old);
    }
}
