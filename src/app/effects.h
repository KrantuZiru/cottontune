// What the tabs of Adjust show: every effect in the order the sound passes through it.
#pragma once
#include <optional>
#include <string>
#include <vector>
#include "app/store.h"
#include "dsp/params.h"

struct Knob { P p; const char* name; float step; std::string (*show)(float); };
struct EffectRow { std::optional<P> on; const char* name; const char* hint; std::vector<Knob> knobs; };
struct EffectGroup { const char* title; Panel tab; std::vector<EffectRow> rows; };
const std::vector<EffectGroup>& effect_groups();
