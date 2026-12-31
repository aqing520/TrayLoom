#pragma once
#include <trayloom/model.h>

namespace trayloom {
class GameOverlay {
    HWND window{};
    HWND game{};
    POINT origin{};
    int lastDpi = 0;
    Tick lastSample = 0;
    std::array<wstring, 4> displayed{};

  public:
    GameOverlay() = default;
    GameOverlay(const GameOverlay&) = delete;
    GameOverlay& operator=(const GameOverlay&) = delete;
    ~GameOverlay() { hide(); }
    void show(HWND target, const Snapshot& s, const Prefs& p);
    void hide();
};
} // namespace trayloom
