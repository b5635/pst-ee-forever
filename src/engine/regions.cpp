// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine/regions.h"

#include "engine/sprite_ptr.h"
#include "engine/sprites.h"
#include "engine/symbols.h"

namespace pstf::engine {
namespace {
template <class T>
T R(uint64_t a) {
  return *reinterpret_cast<const volatile T*>(a);
}
std::string Str(uint64_t p, int n) {
  std::string s;
  for (int i = 0; i < n; ++i) {
    const char c = R<char>(p + i);
    if (!c) break;
    s += (c == ':' || c == ';' || c == ',') ? '_' : c;
  }
  return s;
}
}  // namespace

std::vector<RegionInfo> RegionsNear(int32_t actor) {
  std::vector<RegionInfo> out;
  const uint64_t a = LookupObject(actor);
  if (!a) return out;
  const uint64_t area = R<uint64_t>(a + sym::kOffSpriteArea);
  for (const ObjectInfo& o : AllObjects()) {
    if (o.area != area || o.type != sym::kObjTypeTrigger) continue;
    const uint64_t p = LookupObject(o.id);
    if (!p) continue;
    RegionInfo ri;
    ri.id = o.id;
    ri.kind = R<uint16_t>(p + sym::kOffTrigKind);
    ri.flags = R<uint32_t>(p + sym::kOffTrigFlags);
    ri.trapped = R<uint16_t>(p + sym::kOffTrigTrapped) != 0;
    ri.detected = R<uint16_t>(p + sym::kOffTrigDetected) != 0;
    ri.name = Str(p + sym::kOffObjScriptName, 32);
    ri.script = Str(p + sym::kOffTrigScript, 8);
    ri.l = R<int32_t>(p + sym::kOffTrigBounds);
    ri.t = R<int32_t>(p + sym::kOffTrigBounds + 4);
    ri.r = R<int32_t>(p + sym::kOffTrigBounds + 8);
    ri.b = R<int32_t>(p + sym::kOffTrigBounds + 12);
    const int n = R<uint16_t>(p + sym::kOffTrigVertCount);
    const uint64_t v = R<uint64_t>(p + sym::kOffTrigVerts);
    if (n > 0 && n < 512 && PlausiblePtr(v))
      for (int i = 0; i < n; ++i) {
        ri.xy.push_back(R<int32_t>(v + 8ull * i));
        ri.xy.push_back(R<int32_t>(v + 8ull * i + 4));
      }
    out.push_back(std::move(ri));
  }
  return out;
}

int64_t SetRegionTrap(int32_t id, bool trapped, bool detected) {
  for (const ObjectInfo& o : AllObjects()) {
    if (o.id != id || (o.type != sym::kObjTypeTrigger && o.type != sym::kObjTypeContainer)) continue;
    const uint64_t p = LookupObject(id);
    if (!p) return -1;
    const bool box = o.type == sym::kObjTypeContainer;
    *reinterpret_cast<volatile uint16_t*>(p + (box ? sym::kOffContainerTrapped : sym::kOffTrigTrapped)) = trapped ? 1 : 0;
    *reinterpret_cast<volatile uint16_t*>(p + (box ? sym::kOffContainerDetected : sym::kOffTrigDetected)) = detected ? 1 : 0;
    return R<uint32_t>(p + (box ? sym::kOffContainerFlags : sym::kOffTrigFlags));
  }
  return -1;
}

bool ContainerTrap(int32_t id, bool* trapped, bool* detected) {
  *trapped = *detected = false;
  for (const ObjectInfo& o : AllObjects()) {
    if (o.id != id || o.type != sym::kObjTypeContainer) continue;
    const uint64_t p = LookupObject(id);
    if (!p) return false;
    *trapped = R<uint16_t>(p + sym::kOffContainerTrapped) != 0;
    *detected = R<uint16_t>(p + sym::kOffContainerDetected) != 0;
    return true;
  }
  return false;
}

std::string ActorAreaRes(int32_t actor) {
  const uint64_t a = LookupObject(actor);
  if (!a) return "";
  const uint64_t area = R<uint64_t>(a + sym::kOffSpriteArea);
  if (!PlausiblePtr(area)) return "";
  return Str(area + sym::kOffAreaWed, 8);
}

uint32_t InputMode() {
  const uint64_t g = GameObject();
  return g ? R<uint32_t>(g + sym::kOffGameCutscene) : 0;
}
bool CutsceneMode() {
  const uint64_t g = GameObject();
  return g && R<uint32_t>(g + sym::kOffGameCutscene) == sym::kCutsceneModeOn;
}

}  // namespace pstf::engine
