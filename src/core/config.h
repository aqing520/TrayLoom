#pragma once
#include <trayloom/model.h>
#include <optional>

namespace trayloom {
class Config {
    std::optional<wstring> path;
    wstring filename() const;

  public:
    Config();
    explicit Config(wstring filename);
    Prefs load() const;
    bool save(Prefs p) const;
    bool prepareUpdate(const Prefs& current, bool saved) const;
};
} // namespace trayloom
