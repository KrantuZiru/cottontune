// The ready-made sounds, the three main sliders and your own saved sounds.
#pragma once
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "app/store.h"

struct Preset { const char* group; std::string name; const char* about; Sound sound; };
const std::vector<Preset>& built_in();                      // group by group
const Preset* built_in(const std::string& name);            // or null
bool is_built_in(const std::string& name);

// What each slider sets, from 0 to 100. The settings a slider returns are its group.
Values polish(int v);
Values tune(int v);
Values space(int v);

struct Resolved {
    Values values;                 // every effect setting, so nothing is left over from the sound before
    std::string note;              // for the user, or empty
};
Resolved resolve(const Sound&, const Values& edits, int key_root, int key_minor);

Sound saved_as(const Settings&);                            // the current sound as it was before any change
Sound chosen(const Settings&);                              // the current sound with the sliders where the user left them
void choose_sound(Settings&, const std::string& name);      // as saved, without changes
void move_slider(Settings&, int Settings::*which, int v);   // polish, tune or space; drops the edits it replaces
bool edited(const Settings&);

std::optional<std::string> save_mine(Settings&, std::string name, Sound, Values edits);   // empty if refused
std::optional<std::string> rename_mine(Settings&, const std::string& old, std::string name);
void delete_mine(Settings&, const std::string& name);
