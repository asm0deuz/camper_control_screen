// flash_log.h - saves history points to flash so that they survive a power cut.
//
// Used by: the I/O node, on its own "history" flash partition.
//
// The partition is one long ring of 4 KB sectors that is only ever appended to.
// When it is full, the oldest sector is erased and used again. This spreads wear
// evenly: every sector is erased equally often, roughly once every few weeks.
// Every record has a checksum, so a record cut off by a power failure is skipped
// at the next start and nothing else is lost.
//
// Sector: 16 byte header, then 255 records of 16 bytes. Erased flash reads 0xFF.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "history.h"

namespace camper {

/// Raw flash area. The real one is an ESP32 partition, the tests use RAM.
class FlashArea {
 public:
  virtual ~FlashArea() = default;
  virtual uint32_t size() const = 0;  // bytes, a multiple of SECTOR_SIZE
  virtual bool read(uint32_t address, void *data, uint32_t length) = 0;
  virtual bool write(uint32_t address, const void *data, uint32_t length) = 0;
  /// Erase one sector to 0xFF. Blocks for up to about 100 ms.
  virtual bool erase_sector(uint32_t address) = 0;
};

class FlashLog {
 public:
  static constexpr uint32_t SECTOR_SIZE = 4096;
  static constexpr uint32_t RECORD_SIZE = 16;
  static constexpr uint32_t RECORDS_PER_SECTOR = SECTOR_SIZE / RECORD_SIZE - 1;

  explicit FlashLog(FlashArea &flash) : flash_(flash) {}

  /// Read all saved points, oldest first, and find the place to continue writing.
  /// Blocks while the partition is read: call once at boot.
  /// Returns false if the area is too small to be used.
  bool begin(const std::function<void(const HistoryRecord &)> &restore);

  /// Keep a point in RAM until the next flush().
  void add(const HistoryRecord &record) { pending_.push_back(record); }

  /// Write the waiting points. Call once an hour: a power cut then loses at most
  /// the last hour. Returns false if writing failed; the points are kept and tried
  /// again next time.
  bool flush();

  size_t pending() const { return pending_.size(); }

 private:
  bool start_sector_(uint32_t sector);
  FlashArea &flash_;
  std::vector<HistoryRecord> pending_;
  uint32_t sectors_ = 0;
  uint32_t sector_ = 0;    // sector being written
  uint32_t position_ = 0;  // next free record in it
  uint32_t sequence_ = 0;  // number of the sector being written, 0 = none yet
};

/// Checksum CRC-16/CCITT-FALSE.
uint16_t crc16(const uint8_t *data, size_t length);

}  // namespace camper
