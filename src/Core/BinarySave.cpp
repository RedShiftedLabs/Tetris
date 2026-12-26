#include "BinarySave.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>

namespace BinarySave {
namespace {

constexpr std::array<uint8_t, 4> kMagic{'T', 'S', 'A', 'V'};
constexpr uint16_t kFormatVersion = 1;
constexpr size_t kHeaderSize = 24;
constexpr uint32_t kDefaultMaxInspectPayload = 4u * 1024u * 1024u;

constexpr std::array<uint32_t, 256> MakeCrcTable() {
  std::array<uint32_t, 256> t{};
  for (uint32_t i = 0; i < 256; ++i) {
    uint32_t c = i;
    for (int bit = 0; bit < 8; ++bit) {
      c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
    }
    t[i] = c;
  }
  return t;
}

constexpr auto kCrcTable = MakeCrcTable();

uint32_t UpdateCrc(uint32_t crc, std::span<const uint8_t> bytes) {
  for (uint8_t b : bytes) {
    crc = kCrcTable[(crc ^ b) & 0xFFu] ^ (crc >> 8);
  }
  return crc;
}

void PutU16(uint8_t *dst, uint16_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
}

void PutU32(uint8_t *dst, uint32_t v) {
  dst[0] = static_cast<uint8_t>(v & 0xFFu);
  dst[1] = static_cast<uint8_t>((v >> 8) & 0xFFu);
  dst[2] = static_cast<uint8_t>((v >> 16) & 0xFFu);
  dst[3] = static_cast<uint8_t>((v >> 24) & 0xFFu);
}

void PutU64(uint8_t *dst, uint64_t v) {
  for (int i = 0; i < 8; ++i) {
    dst[i] = static_cast<uint8_t>((v >> (i * 8)) & 0xFFu);
  }
}

uint16_t GetU16(const uint8_t *src) {
  return static_cast<uint16_t>(src[0]) |
         (static_cast<uint16_t>(src[1]) << 8);
}

uint32_t GetU32(const uint8_t *src) {
  return static_cast<uint32_t>(src[0]) |
         (static_cast<uint32_t>(src[1]) << 8) |
         (static_cast<uint32_t>(src[2]) << 16) |
         (static_cast<uint32_t>(src[3]) << 24);
}

uint64_t GetU64(const uint8_t *src) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) {
    v |= static_cast<uint64_t>(src[i]) << (i * 8);
  }
  return v;
}

uint32_t ComputeFrameCrc(std::span<const uint8_t> header24,
                         std::span<const uint8_t> payload) {
  uint32_t crc = 0xFFFFFFFFu;
  // Cover kind (4..5), version (6..7), payloadSize (8..11), savedUnixMs (16..23)
  crc = UpdateCrc(crc, header24.subspan(4, 8));
  crc = UpdateCrc(crc, header24.subspan(16, 8));
  crc = UpdateCrc(crc, payload);
  return crc ^ 0xFFFFFFFFu;
}

bool ValidKind(uint16_t raw) {
  return raw >= static_cast<uint16_t>(SaveKind::Profile) &&
         raw <= static_cast<uint16_t>(SaveKind::Seasonal);
}

std::optional<SavePacket> TryReadSingle(const std::filesystem::path &path,
                                        std::optional<SaveKind> expectedKind,
                                        uint32_t maxPayloadBytes) {
  if (path.empty()) {
    return std::nullopt;
  }
  std::error_code ec;
  const uint64_t fileSize = std::filesystem::file_size(path, ec);
  if (ec || fileSize < kHeaderSize ||
      fileSize > kHeaderSize + static_cast<uint64_t>(maxPayloadBytes)) {
    return std::nullopt;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return std::nullopt;
  }
  std::array<uint8_t, kHeaderSize> hdr{};
  if (!in.read(reinterpret_cast<char *>(hdr.data()), kHeaderSize)) {
    return std::nullopt;
  }
  if (!std::equal(kMagic.begin(), kMagic.end(), hdr.begin())) {
    return std::nullopt;
  }
  const uint16_t rawKind = GetU16(hdr.data() + 4);
  const uint16_t version = GetU16(hdr.data() + 6);
  const uint32_t payloadSize = GetU32(hdr.data() + 8);
  const uint32_t expectedCrc = GetU32(hdr.data() + 12);
  const uint64_t savedUnixMs = GetU64(hdr.data() + 16);

  if (!ValidKind(rawKind) || version != kFormatVersion ||
      payloadSize > maxPayloadBytes ||
      static_cast<uint64_t>(payloadSize) + kHeaderSize != fileSize) {
    return std::nullopt;
  }
  const auto kind = static_cast<SaveKind>(rawKind);
  if (expectedKind && kind != *expectedKind) {
    return std::nullopt;
  }

  std::vector<uint8_t> payload(payloadSize);
  if (payloadSize > 0 &&
      !in.read(reinterpret_cast<char *>(payload.data()), payloadSize)) {
    return std::nullopt;
  }
  char extra = 0;
  if (in.read(&extra, 1)) {
    return std::nullopt;
  }
  if (ComputeFrameCrc(hdr, payload) != expectedCrc) {
    return std::nullopt;
  }
  return SavePacket{kind, savedUnixMs, std::move(payload)};
}

bool WriteAtomicParts(const std::filesystem::path &path, SaveKind kind,
                      std::span<const uint8_t> part1,
                      std::span<const uint8_t> part2, bool rotateBackup) {
  auto temp = path;
  temp += ".tmp";
  {
    std::ofstream out(temp, std::ios::binary | std::ios::trunc);
    if (!out) {
      return false;
    }
    if (!part1.empty()) {
      out.write(reinterpret_cast<const char *>(part1.data()),
                static_cast<std::streamsize>(part1.size()));
    }
    if (!part2.empty()) {
      out.write(reinterpret_cast<const char *>(part2.data()),
                static_cast<std::streamsize>(part2.size()));
    }
    out.flush();
    out.close();
    if (!out) {
      std::error_code ec;
      std::filesystem::remove(temp, ec);
      return false;
    }
  }

  if (rotateBackup) {
    std::error_code ec;
    if (std::filesystem::exists(path, ec) &&
        TryReadSingle(path, kind, kDefaultMaxInspectPayload).has_value()) {
      const auto bak = BackupPath(path);
      auto bakTmp = bak;
      bakTmp += ".tmp";
      if (std::filesystem::copy_file(
              path, bakTmp, std::filesystem::copy_options::overwrite_existing,
              ec) &&
          !ec) {
        std::filesystem::rename(bakTmp, bak, ec);
      }
      if (ec) {
        std::filesystem::remove(bakTmp, ec);
      }
    }
  }

  std::error_code ec;
  std::filesystem::rename(temp, path, ec);
  if (ec) {
    std::filesystem::remove(temp, ec);
    return false;
  }
  return true;
}

} // namespace

uint32_t Crc32(std::span<const uint8_t> bytes) {
  return UpdateCrc(0xFFFFFFFFu, bytes) ^ 0xFFFFFFFFu;
}

void Writer::WriteU8(uint8_t v) { m_buf.push_back(v); }

void Writer::WriteU16(uint16_t v) {
  uint8_t b[2];
  PutU16(b, v);
  m_buf.insert(m_buf.end(), b, b + 2);
}

void Writer::WriteU32(uint32_t v) {
  uint8_t b[4];
  PutU32(b, v);
  m_buf.insert(m_buf.end(), b, b + 4);
}

void Writer::WriteU64(uint64_t v) {
  uint8_t b[8];
  PutU64(b, v);
  m_buf.insert(m_buf.end(), b, b + 8);
}

void Writer::WriteI32(int32_t v) { WriteU32(static_cast<uint32_t>(v)); }

void Writer::WriteI64(int64_t v) { WriteU64(static_cast<uint64_t>(v)); }

void Writer::WriteF64(double v) {
  uint64_t bits = 0;
  static_assert(sizeof(double) == sizeof(uint64_t));
  std::memcpy(&bits, &v, sizeof(bits));
  WriteU64(bits);
}

void Writer::WriteVarU32(uint32_t v) {
  while (v >= 0x80u) {
    m_buf.push_back(static_cast<uint8_t>((v & 0x7Fu) | 0x80u));
    v >>= 7;
  }
  m_buf.push_back(static_cast<uint8_t>(v));
}

void Writer::WriteString(std::string_view text) {
  const size_t clamped =
      std::min<size_t>(text.size(), std::numeric_limits<uint16_t>::max());
  WriteU16(static_cast<uint16_t>(clamped));
  const auto *ptr = reinterpret_cast<const uint8_t *>(text.data());
  m_buf.insert(m_buf.end(), ptr, ptr + clamped);
}

void Writer::WriteBytes(std::span<const uint8_t> bytes) {
  m_buf.insert(m_buf.end(), bytes.begin(), bytes.end());
}

bool Reader::ReadU8(uint8_t &out) {
  if (m_pos + 1 > m_data.size()) {
    return false;
  }
  out = m_data[m_pos++];
  return true;
}

bool Reader::ReadBool(bool &out) {
  uint8_t v = 0;
  if (!ReadU8(v) || v > 1) {
    return false;
  }
  out = (v != 0);
  return true;
}

bool Reader::ReadU16(uint16_t &out) {
  if (m_pos + 2 > m_data.size()) {
    return false;
  }
  out = GetU16(m_data.data() + m_pos);
  m_pos += 2;
  return true;
}

bool Reader::ReadU32(uint32_t &out) {
  if (m_pos + 4 > m_data.size()) {
    return false;
  }
  out = GetU32(m_data.data() + m_pos);
  m_pos += 4;
  return true;
}

bool Reader::ReadU64(uint64_t &out) {
  if (m_pos + 8 > m_data.size()) {
    return false;
  }
  out = GetU64(m_data.data() + m_pos);
  m_pos += 8;
  return true;
}

bool Reader::ReadI32(int32_t &out) {
  uint32_t raw = 0;
  if (!ReadU32(raw)) {
    return false;
  }
  out = static_cast<int32_t>(raw);
  return true;
}

bool Reader::ReadI64(int64_t &out) {
  uint64_t raw = 0;
  if (!ReadU64(raw)) {
    return false;
  }
  out = static_cast<int64_t>(raw);
  return true;
}

bool Reader::ReadF64(double &out) {
  uint64_t bits = 0;
  if (!ReadU64(bits)) {
    return false;
  }
  std::memcpy(&out, &bits, sizeof(out));
  return true;
}

bool Reader::ReadVarU32(uint32_t &out) {
  uint32_t result = 0;
  for (int shift = 0; shift < 35; shift += 7) {
    uint8_t byte = 0;
    if (!ReadU8(byte)) {
      return false;
    }
    if (shift == 28 && byte > 0x0Fu) {
      return false;
    }
    result |= static_cast<uint32_t>(byte & 0x7Fu) << shift;
    if ((byte & 0x80u) == 0) {
      out = result;
      return true;
    }
  }
  return false;
}

bool Reader::ReadString(std::string &out, size_t maxBytes) {
  uint16_t len = 0;
  if (!ReadU16(len) || len > maxBytes || m_pos + len > m_data.size()) {
    return false;
  }
  out.assign(reinterpret_cast<const char *>(m_data.data() + m_pos), len);
  m_pos += len;
  return true;
}

bool Reader::ReadBytes(std::span<uint8_t> out) {
  if (m_pos + out.size() > m_data.size()) {
    return false;
  }
  std::memcpy(out.data(), m_data.data() + m_pos, out.size());
  m_pos += out.size();
  return true;
}

std::filesystem::path BackupPath(const std::filesystem::path &p) {
  auto bak = p;
  bak += ".bak";
  return bak;
}

bool WriteFile(const std::filesystem::path &path, SaveKind kind,
               std::span<const uint8_t> payload, bool rotateBackup) {
  if (path.empty() ||
      payload.size() > std::numeric_limits<uint32_t>::max() - kHeaderSize) {
    return false;
  }

  std::array<uint8_t, kHeaderSize> hdr{};
  std::memcpy(hdr.data(), kMagic.data(), kMagic.size());
  PutU16(hdr.data() + 4, static_cast<uint16_t>(kind));
  PutU16(hdr.data() + 6, kFormatVersion);
  PutU32(hdr.data() + 8, static_cast<uint32_t>(payload.size()));
  const uint64_t nowMs = static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::system_clock::now().time_since_epoch())
          .count());
  PutU64(hdr.data() + 16, nowMs);
  PutU32(hdr.data() + 12, ComputeFrameCrc(hdr, payload));

  return WriteAtomicParts(path, kind, hdr, payload, rotateBackup);
}

bool WriteRawPacket(const std::filesystem::path &path, SaveKind expectedKind,
                    std::span<const uint8_t> packetBytes,
                    uint32_t maxPayloadBytes, bool rotateBackup) {
  if (path.empty() || packetBytes.size() < kHeaderSize ||
      packetBytes.size() >
          kHeaderSize + static_cast<size_t>(maxPayloadBytes)) {
    return false;
  }
  if (!std::equal(kMagic.begin(), kMagic.end(), packetBytes.begin())) {
    return false;
  }
  const uint16_t rawKind = GetU16(packetBytes.data() + 4);
  const uint16_t version = GetU16(packetBytes.data() + 6);
  const uint32_t payloadSize = GetU32(packetBytes.data() + 8);
  const uint32_t expectedCrc = GetU32(packetBytes.data() + 12);

  if (!ValidKind(rawKind) || static_cast<SaveKind>(rawKind) != expectedKind ||
      version != kFormatVersion || payloadSize > maxPayloadBytes ||
      static_cast<size_t>(payloadSize) + kHeaderSize != packetBytes.size()) {
    return false;
  }

  const auto hdr = packetBytes.subspan(0, kHeaderSize);
  const auto payload = packetBytes.subspan(kHeaderSize);
  if (ComputeFrameCrc(hdr, payload) != expectedCrc) {
    return false;
  }

  return WriteAtomicParts(path, expectedKind, packetBytes, {}, rotateBackup);
}

std::optional<SavePacket> ReadFile(const std::filesystem::path &path,
                                   SaveKind expectedKind,
                                   uint32_t maxPayloadBytes,
                                   bool fallbackBackup) {
  if (auto pkt = TryReadSingle(path, expectedKind, maxPayloadBytes)) {
    return pkt;
  }
  if (fallbackBackup) {
    return TryReadSingle(BackupPath(path), expectedKind, maxPayloadBytes);
  }
  return std::nullopt;
}

std::optional<SavePacket> ReadAnyFile(const std::filesystem::path &path,
                                      uint32_t maxPayloadBytes) {
  return TryReadSingle(path, std::nullopt, maxPayloadBytes);
}

std::optional<SaveKind> PeekKind(const std::filesystem::path &path) {
  if (auto pkt = TryReadSingle(path, std::nullopt, kDefaultMaxInspectPayload)) {
    return pkt->kind;
  }
  return std::nullopt;
}

} // namespace BinarySave
