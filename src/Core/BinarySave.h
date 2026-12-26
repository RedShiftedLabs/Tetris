#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace BinarySave {

enum class SaveKind : uint16_t {
  Profile = 1,
  Records = 2,
  RunCheckpoint = 3,
  Replay = 4,
  Seasonal = 5,
};

struct SavePacket {
  SaveKind kind{};
  uint64_t savedUnixMs = 0;
  std::vector<uint8_t> payload;
};

[[nodiscard]] uint32_t Crc32(std::span<const uint8_t> bytes);

class Writer {
public:
  void Reserve(size_t bytes) { m_buf.reserve(bytes); }
  void WriteU8(uint8_t v);
  void WriteBool(bool v) { WriteU8(v ? 1u : 0u); }
  void WriteU16(uint16_t v);
  void WriteU32(uint32_t v);
  void WriteU64(uint64_t v);
  void WriteI32(int32_t v);
  void WriteI64(int64_t v);
  void WriteF64(double v);
  void WriteVarU32(uint32_t v);
  void WriteString(std::string_view text);
  void WriteBytes(std::span<const uint8_t> bytes);

  [[nodiscard]] const std::vector<uint8_t> &Data() const { return m_buf; }

private:
  std::vector<uint8_t> m_buf;
};

class Reader {
public:
  explicit Reader(std::span<const uint8_t> data) : m_data(data) {}

  [[nodiscard]] bool ReadU8(uint8_t &out);
  [[nodiscard]] bool ReadBool(bool &out);
  [[nodiscard]] bool ReadU16(uint16_t &out);
  [[nodiscard]] bool ReadU32(uint32_t &out);
  [[nodiscard]] bool ReadU64(uint64_t &out);
  [[nodiscard]] bool ReadI32(int32_t &out);
  [[nodiscard]] bool ReadI64(int64_t &out);
  [[nodiscard]] bool ReadF64(double &out);
  [[nodiscard]] bool ReadVarU32(uint32_t &out);
  [[nodiscard]] bool ReadString(std::string &out, size_t maxBytes = 1024);
  [[nodiscard]] bool ReadBytes(std::span<uint8_t> out);

  [[nodiscard]] bool AtEnd() const { return m_pos == m_data.size(); }
  [[nodiscard]] size_t Remaining() const { return m_data.size() - m_pos; }

private:
  std::span<const uint8_t> m_data;
  size_t m_pos = 0;
};

[[nodiscard]] std::filesystem::path BackupPath(const std::filesystem::path &p);

[[nodiscard]] bool WriteFile(const std::filesystem::path &path, SaveKind kind,
                             std::span<const uint8_t> payload,
                             bool rotateBackup = false);

[[nodiscard]] bool WriteRawPacket(const std::filesystem::path &path,
                                  SaveKind expectedKind,
                                  std::span<const uint8_t> packetBytes,
                                  uint32_t maxPayloadBytes,
                                  bool rotateBackup = false);

[[nodiscard]] std::optional<SavePacket>
ReadFile(const std::filesystem::path &path, SaveKind expectedKind,
         uint32_t maxPayloadBytes, bool fallbackBackup = false);

[[nodiscard]] std::optional<SavePacket>
ReadAnyFile(const std::filesystem::path &path, uint32_t maxPayloadBytes);

[[nodiscard]] std::optional<SaveKind>
PeekKind(const std::filesystem::path &path);

} // namespace BinarySave
