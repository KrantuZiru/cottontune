// Which device to use.
#pragma once
#include <optional>
#include "app/store.h"
#include "audio/backend.h"

bool is_cable(const Device&);
std::vector<Device> usable(const std::vector<Device>&);   // everything except the virtual cable
std::optional<Device> pick_mic(const std::vector<Mic>& preferred, const std::vector<Device>& connected);
void prefer(std::vector<Mic>&, const Device&);            // moves it to the top, keeping its level
std::optional<Device> pick_cable(const std::string& saved_id, const std::vector<Device>& outputs);
