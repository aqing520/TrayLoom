#pragma once
#include <trayloom/model.h>

namespace trayloom {
class Config {
    wstring path;

  public:
    Config();
    explicit Config(wstring filename);
    Prefs load() const;
    bool save(Prefs p) const;
};
} // namespace trayloom
