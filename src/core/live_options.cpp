// SPDX-License-Identifier: GPL-2.0-or-later
#include "core/live_options.h"

#include <map>

namespace pstf {
namespace {

std::map<std::string, LiveSetter, std::less<>>& Table() {
  static std::map<std::string, LiveSetter, std::less<>> t;
  return t;
}

}  // namespace

void RegisterLive(const char* id, LiveSetter fn) {
  if (id && fn) Table()[id] = fn;
}

bool IsLive(std::string_view id) { return Table().find(id) != Table().end(); }

bool ApplyLive(std::string_view id, int value) {
  const auto it = Table().find(id);
  if (it == Table().end()) return false;
  it->second(id, value);
  return true;
}

size_t LiveCount() { return Table().size(); }

}  // namespace pstf
