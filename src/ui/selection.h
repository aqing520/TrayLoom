#pragma once
#include "panel.h"

namespace trayloom {
struct Selection {
    int current = 0;
    std::vector<std::pair<int, wstring>> items;
    void add(int value, wstring label) { items.emplace_back(value, std::move(label)); }
};

Selection processOptions(const Process& row, Module page, NetworkRank mode, const Prefs& prefs);
Selection selectionFor(int id, const Prefs& p, const PanelState& ui, const Frame& s);
} // namespace trayloom
