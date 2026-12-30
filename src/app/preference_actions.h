#pragma once
#include <trayloom/model.h>

namespace trayloom {
// Apply a resolved control value without touching windows, storage or the sampler.
void applyPreference(Prefs& p, Module page, int id, int value);
} // namespace trayloom
