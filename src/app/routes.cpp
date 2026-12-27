#include "app/routes.h"
#include <algorithm>

bool is_cable(const Device& d) { return d.name.find("VB-Audio") != std::string::npos; }

namespace {
// Inputs that carry the PC's own sound, or another program's. Only used when chosen on purpose.
bool is_loopback(const Device& d) {
    for (const char* n : {"Stereo Mix", "Stereomix", "What U Hear", "Wave Out Mix", "Loopback", "Virtual", "Voicemod"})
        if (d.name.find(n) != std::string::npos) return true;
    return false;
}
}

std::vector<Device> usable(const std::vector<Device>& all) {
    std::vector<Device> r;
    for (auto& d : all) if (!is_cable(d)) r.push_back(d);
    return r;
}

std::optional<Device> pick_mic(const std::vector<Mic>& preferred, const std::vector<Device>& connected) {
    const auto mics = usable(connected);
    for (auto& want : preferred) {
        for (auto& d : mics) if (d.id == want.id) return d;
        for (auto& d : mics) if (d.name == want.name) return d;
    }
    for (auto& d : mics) if (!is_loopback(d)) return d;
    return std::nullopt;
}

void prefer(std::vector<Mic>& list, const Device& d) {
    auto it = std::find_if(list.begin(), list.end(), [&](auto& m) { return m.id == d.id; });
    if (it == list.end()) it = std::find_if(list.begin(), list.end(), [&](auto& m) { return m.name == d.name; });
    Mic m{d.id, d.name};
    if (it != list.end()) { m.gain_db = it->gain_db; list.erase(it); }
    list.insert(list.begin(), m);
}

std::optional<Device> pick_cable(const std::string& saved, const std::vector<Device>& outputs) {
    for (auto& d : outputs) if (!saved.empty() && d.id == saved) return d;
    for (auto& d : outputs) if (is_cable(d) && d.name.starts_with("CABLE Input")) return d;
    return std::nullopt;
}
