#pragma once
#include <trayloom/device_data.h>
#include <windows.h>
#include <memory>

namespace trayloom {
class DiskProbe {
    struct State;
    std::unique_ptr<State> state;

  public:
    DiskProbe();
    ~DiskProbe();
    // 0: physical _Total I/O, Windows volume details. 1..26: logical A:..Z:.
    // now is GetTickCount64(); I/O is bytes/sec and raw PDH bytes, not lifetime SMART totals.
    DiskData read(int volume, bool detail, unsigned long long now);
    void close();
};

std::vector<BluetoothDevice> bluetoothDevices();
} // namespace trayloom
