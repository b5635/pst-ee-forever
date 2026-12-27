// SPDX-License-Identifier: GPL-2.0-or-later
// unpack_7z.h over the LZMA SDK's 7z decoder (third_party/lzma/README.md). It decodes one solid block at a time into
// memory: package.sh caps the blocks (-ms=64m), so that stays small whatever the release weighs.
#include "unpack_7z.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <mutex>
#include <vector>

#include "7z.h"
#include "7zAlloc.h"
#include "7zCrc.h"
#include "7zFile.h"

namespace pstf::sevenzip {
namespace {

const ISzAlloc kAlloc = {SzAlloc, SzFree};
constexpr UInt32 kUnixExtension = 0x8000;  // 7-Zip on Linux (and p7zip): st_mode in the high 16 bits of the attributes

std::string Utf8(const std::vector<UInt16>& w) {
  std::string s;
  for (size_t i = 0; i < w.size() && w[i]; ++i) {
    unsigned c = w[i];
    if (c >= 0xD800 && c < 0xDC00 && i + 1 < w.size() && w[i + 1] >= 0xDC00 && w[i + 1] < 0xE000)
      c = 0x10000 + ((c - 0xD800) << 10) + (w[++i] - 0xDC00);
    if (c < 0x80) {
      s += static_cast<char>(c);
    } else if (c < 0x800) {
      s += static_cast<char>(0xC0 | (c >> 6));
      s += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
      s += static_cast<char>(0xE0 | (c >> 12));
      s += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      s += static_cast<char>(0x80 | (c & 0x3F));
    } else {
      s += static_cast<char>(0xF0 | (c >> 18));
      s += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
      s += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
      s += static_cast<char>(0x80 | (c & 0x3F));
    }
  }
  return s;
}

// Stays inside the folder it is unpacked into: relative, no ".." part. Backslashes count as separators too.
bool SafeName(const std::string& n) {
  if (n.empty() || n[0] == '/' || n[0] == '\\') return false;
  size_t start = 0;
  for (size_t i = 0; i <= n.size(); ++i) {
    if (i < n.size() && n[i] != '/' && n[i] != '\\') continue;
    if (n.compare(start, i - start, "..") == 0 && i - start == 2) return false;
    start = i + 1;
  }
  return true;
}

bool MakeDirs(const std::string& path) {  // every folder of `path`, itself included
  for (size_t i = 1; i <= path.size(); ++i) {
    if (i < path.size() && path[i] != '/') continue;
    const std::string d = path.substr(0, i);
    if (mkdir(d.c_str(), 0755) != 0 && errno != EEXIST) return false;
  }
  return true;
}

std::string Why(SRes r) {
  switch (r) {
    case SZ_ERROR_UNSUPPORTED: return "the archive uses a method this decoder does not know";
    case SZ_ERROR_CRC: return "CRC error, the download is damaged";
    case SZ_ERROR_MEM: return "not enough memory";
    case SZ_ERROR_READ: return "read error";
    case SZ_ERROR_NO_ARCHIVE:
    case SZ_ERROR_ARCHIVE:
    case SZ_ERROR_DATA:
    case SZ_ERROR_INPUT_EOF: return "not a 7z archive, or a damaged one";
    default: return "7z error " + std::to_string(r);
  }
}

struct Archive {
  CFileInStream in{};
  CLookToRead2 look{};
  std::vector<Byte> buf = std::vector<Byte>(1 << 18);
  CSzArEx db{};
  bool open = false;
  UInt32 block = 0xFFFFFFFF;  // the solid block in `out` (the SDK's cache)
  Byte* out = nullptr;
  size_t out_size = 0;
  ~Archive() {
    ISzAlloc_Free(&kAlloc, out);
    SzArEx_Free(&db, &kAlloc);
    if (open) File_Close(&in.file);
  }
};

}  // namespace

bool Is7z(const std::string& file) {
  static const unsigned char kSig[6] = {'7', 'z', 0xBC, 0xAF, 0x27, 0x1C};
  unsigned char b[6] = {};
  const int fd = open(file.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  const bool yes = read(fd, b, sizeof b) == static_cast<ssize_t>(sizeof b) && std::memcmp(b, kSig, sizeof b) == 0;
  close(fd);
  return yes;
}

bool Unpack(const std::string& archive, const std::string& dir, std::string* err) {
  static std::once_flag crc;
  std::call_once(crc, [] { CrcGenerateTable(); });
  Archive a;
  File_Construct(&a.in.file);
  if (InFile_Open(&a.in.file, archive.c_str()) != 0) {
    *err = "cannot open " + archive + ": " + std::strerror(errno);
    return false;
  }
  a.open = true;
  FileInStream_CreateVTable(&a.in);
  a.in.wres = 0;
  LookToRead2_CreateVTable(&a.look, False);
  a.look.buf = a.buf.data();
  a.look.bufSize = a.buf.size();
  a.look.realStream = &a.in.vt;
  LookToRead2_INIT(&a.look);
  SzArEx_Init(&a.db);
  SRes r = SzArEx_Open(&a.db, &a.look.vt, &kAlloc, &kAlloc);
  if (r != SZ_OK) {
    *err = Why(r);
    return false;
  }
  std::vector<UInt16> wname;
  for (UInt32 i = 0; i < a.db.NumFiles; ++i) {
    wname.assign(SzArEx_GetFileNameUtf16(&a.db, i, nullptr), 0);
    SzArEx_GetFileNameUtf16(&a.db, i, wname.data());
    const std::string name = Utf8(wname);
    if (!SafeName(name)) {
      *err = "a name that leaves the folder: " + name;
      return false;
    }
    const std::string path = dir + "/" + name;
    const UInt32 attrib = SzBitWithVals_Check(&a.db.Attribs, i) ? a.db.Attribs.Vals[i] : 0;
    const bool unix_mode = (attrib & kUnixExtension) != 0;
    const mode_t mode = unix_mode ? static_cast<mode_t>(attrib >> 16) : 0;
    if (SzArEx_IsDir(&a.db, i)) {
      if (!MakeDirs(path)) {
        *err = "cannot make the folder " + path + ": " + std::strerror(errno);
        return false;
      }
      continue;
    }
    if (unix_mode && S_ISLNK(mode)) continue;  // no links: everything we ship is a plain file
    size_t offset = 0, size = 0;
    r = SzArEx_Extract(&a.db, &a.look.vt, i, &a.block, &a.out, &a.out_size, &offset, &size, &kAlloc, &kAlloc);
    if (r != SZ_OK) {
      *err = Why(r) + " (" + name + ")";
      return false;
    }
    const size_t slash = path.rfind('/');
    if (!MakeDirs(path.substr(0, slash))) {
      *err = "cannot make the folder for " + path + ": " + std::strerror(errno);
      return false;
    }
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    bool ok = fd >= 0;
    for (size_t done = 0; ok && done < size;) {
      const ssize_t n = write(fd, a.out + offset + done, size - done);
      ok = n > 0;
      if (ok) done += static_cast<size_t>(n);
    }
    ok = ok && fchmod(fd, unix_mode ? (mode & 0777) : 0644) == 0;
    const int saved = errno;
    if (fd >= 0) ok = close(fd) == 0 && ok;
    if (!ok) {
      *err = "cannot write " + path + ": " + std::strerror(saved);
      return false;
    }
  }
  return true;
}

}  // namespace pstf::sevenzip
