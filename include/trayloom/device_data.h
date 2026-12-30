#pragma once
#include <trayloom/caption.h>
#include <string>
#include <vector>

namespace trayloom {
struct DiskData {
    std::vector<int> volumes;
    std::wstring drive, model;
    Caption health, partial, reliability;
    double total = -1, used = -1, read = -1, write = -1, temperature = -1, wear = -1, readTotal = -1, writeTotal = -1;
};

struct BluetoothDevice {
    std::wstring name;
    bool connected = false;
    double battery = -1;
};
} // namespace trayloom
