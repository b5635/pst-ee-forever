// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/dialog_state.h"

#include "engine/sprite_ptr.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {
template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const volatile T*>(a);
}
}  // namespace

uint64_t WorldScreen() {
  const uint64_t c = R<uint64_t>(sym::kVaBaldurChitin);
  return PlausiblePtr(c) ? R<uint64_t>(c + sym::kOffChitinWorldScreen) : 0;
}

uint64_t DialogSprite() {
  const uint64_t w = WorldScreen();
  if (!PlausiblePtr(w) || !R<uint8_t>(w + sym::kOffWorldInDialog)) return 0;
  const uint64_t d = R<uint64_t>(w + sym::kOffWorldDialogSprite);
  return PlausiblePtr(d) && R<int32_t>(d + sym::kOffDlgActive) ? d : 0;
}

uint64_t DialogEntryOnScreen() {
  const uint64_t d = DialogSprite();
  if (!d) return 0;
  const int32_t n = R<int32_t>(d + sym::kOffDlgEntryCount), cur = R<int32_t>(d + sym::kOffDlgCurrent);
  const uint64_t arr = R<uint64_t>(d + sym::kOffDlgEntries);
  if (cur < 0 || cur >= n || n > 100000 || !PlausiblePtr(arr)) return 0;
  const uint64_t e = R<uint64_t>(arr + 8ull * cur);
  return PlausiblePtr(e) ? e : 0;
}

}  // namespace pstf::engine
