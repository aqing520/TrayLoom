#pragma once
#include <trayloom/model.h>

namespace trayloom {
class Config {
    wstring path, command;

  public:
    Config();
    explicit Config(wstring filename);
    Prefs load() const;
    bool save(Prefs p) const;
    bool startup() const;
    bool setStartup(bool enable) const;
};
} // namespace trayloom
