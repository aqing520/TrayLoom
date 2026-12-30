#pragma once
#include <trayloom/model.h>

namespace trayloom {
Pack readPack();
double packagePower();
Thermal readThermal(bool extended, Tick now);
void memoryDetails(Snapshot& s);
} // namespace trayloom
