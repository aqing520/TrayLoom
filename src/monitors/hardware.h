#pragma once
#include <trayloom/model.h>

namespace trayloom {
Pack readPack();
double packagePower();
enum class SensorMode { CpuOnly, Temperatures, Fans, Detail };
Thermal readThermal(SensorMode mode, Tick now);
void memoryDetails(Snapshot& s);
} // namespace trayloom
