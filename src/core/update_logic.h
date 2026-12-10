// SPDX-License-Identifier: GPL-2.0-or-later
// The options window's update check, the part without network or files: versions from tags, and the GitHub
// "latest release" answer read down to the one zip that holds the mod (tools/package.ps1 names it
// pst_forever-vX.Y.Z.zip; the lighting and HD art zips are on Nexus Mods only, never in a GitHub release).
#pragma once
#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace pstf {

// "v0.1.12", "0.1.12", "v0.1.12-3-gabc123" (git describe past the tag) -> {0, 1, 12}. Nothing usable -> nullopt.
std::optional<std::array<int, 3>> ParseVersion(std::string_view s);
// true when `latest` is a higher version than `have`. A build whose version can't be read never asks to update.
bool IsNewer(std::string_view latest, std::string_view have);

struct ReleaseInfo {
  std::string tag;          // "v0.1.13"
  std::string page;         // html_url: the release page, for "What's new"
  std::string asset_name;   // pst_forever-v0.1.13.zip
  std::string asset_url;    // browser_download_url
  long long asset_size = 0;
  std::string sha256;       // lower-case hex from the asset's "digest" ("sha256:..."), "" when GitHub gave none
};

// The body of GET /repos/OWNER/REPO/releases/latest. nullopt = not a release, a draft or prerelease, or no mod zip in it.
std::optional<ReleaseInfo> ParseLatestRelease(std::string_view json);

// Files of an unpacked release zip that may be written into the game folder: relative paths only, no "..", no drive,
// and only what the mod zip holds (the three exes/dlls at the top, the pst_forever folder, files in override). Anything
// else (its README at the top, sub folders of override) is skipped.
bool SafeInstallPath(std::string_view rel);

}  // namespace pstf
