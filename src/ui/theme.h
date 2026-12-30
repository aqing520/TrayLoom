#pragma once

namespace trayloom {
struct Theme {
    unsigned bg, popup, text, muted, rule, track, blue, orange, selected;
    explicit Theme(bool dark) {
        if (dark) {
            bg = 0x262628;
            popup = 0x303033;
            text = 0xf6f6f8;
            muted = 0xb3b3bb;
            rule = 0x424246;
            track = 0x4c4c50;
            blue = 0x338ced;
            orange = 0xe76624;
            selected = 0x404044;
        } else {
            bg = 0xfafafa;
            popup = 0xffffff;
            text = 0x19191c;
            muted = 0x63636b;
            rule = 0xe1e1e6;
            track = 0xdddddf;
            blue = 0x257de0;
            orange = 0xd95c16;
            selected = 0xe7e7eb;
        }
    }
};
} // namespace trayloom
