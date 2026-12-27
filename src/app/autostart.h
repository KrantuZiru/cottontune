// Opening the app when the user signs in to Windows. Windows keeps the choice, not our settings file, so it is always
// what Task Manager and Windows Settings show too.
#pragma once
#include <string>

struct AutoStart {
    std::wstring command;                        // what Windows runs, or empty: can't be used
    std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion";          // in the user's own part of the registry
    bool on() const;                             // this copy of the app is started, and not switched off in Task Manager
    bool set(bool) const;                        // false if Windows refused
    void bring_along() const;                    // from when the app was called Krantu Voice
};
