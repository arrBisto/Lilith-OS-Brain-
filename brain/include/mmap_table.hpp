#pragma once

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace lilith::io {

struct BinaryTableHeader {
  uint32_t magic;       // 0x4C494C54 ('LILT')
  uint32_t version;
  uint64_t entryCount;
};

struct BinaryEntry {
  uint64_t keyHash;
  uint32_t valueOffset;
  uint32_t valueLength;
};

inline constexpr uint64_t fnv1a_64(std::string_view s) noexcept {
  uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s) {
    h ^= c;
    h *= 1099511628211ULL;
  }
  return h;
}

class MmapReadonlyTable {
 public:
  MmapReadonlyTable() = default;
  ~MmapReadonlyTable() { close(); }

  bool open_file(const char* path, uint32_t expected_version) {
    close();
    fd_ = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd_ < 0) return false;

    struct stat st{};
    if (::fstat(fd_, &st) != 0 || static_cast<size_t>(st.st_size) < sizeof(BinaryTableHeader)) {
      close();
      return false;
    }

    size_ = static_cast<size_t>(st.st_size);
    base_ = static_cast<const uint8_t*>(::mmap(nullptr, size_, PROT_READ, MAP_SHARED, fd_, 0));
    if (base_ == MAP_FAILED) {
      base_ = nullptr;
      close();
      return false;
    }

    const auto* hdr = reinterpret_cast<const BinaryTableHeader*>(base_);
    if (hdr->magic != 0x4C494C54U || hdr->version != expected_version) {
      close();
      return false;
    }
    count_ = hdr->entryCount;
    return true;
  }

  std::string_view find(std::string_view key) const noexcept {
    if (!base_ || count_ == 0) return {};
    const auto* entries = reinterpret_cast<const BinaryEntry*>(base_ + sizeof(BinaryTableHeader));
    const uint64_t target = fnv1a_64(key);
    const auto* it = std::lower_bound(
        entries, entries + count_, target, [](const BinaryEntry& e, uint64_t h) { return e.keyHash < h; });
    if (it == entries + count_ || it->keyHash != target) return {};
    if (static_cast<size_t>(it->valueOffset) + it->valueLength > size_) return {};
    return std::string_view(reinterpret_cast<const char*>(base_ + it->valueOffset), it->valueLength);
  }

  void close() {
    if (base_) ::munmap(const_cast<uint8_t*>(base_), size_);
    if (fd_ >= 0) ::close(fd_);
    base_ = nullptr;
    size_ = 0;
    count_ = 0;
    fd_ = -1;
  }

 private:
  int fd_ = -1;
  const uint8_t* base_ = nullptr;
  size_t size_ = 0;
  uint64_t count_ = 0;
};

}  // namespace lilith::io
