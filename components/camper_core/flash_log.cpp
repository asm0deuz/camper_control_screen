// flash_log.cpp - see flash_log.h.
#include "flash_log.h"

#include <algorithm>
#include <cstring>

namespace camper {

namespace {
constexpr uint32_t MAGIC = 0x31504D43;  // "CMP1"; change the digit if the format changes

struct Header {
  uint32_t magic;
  uint32_t sequence;  // counts up for every sector started, shows which is newest
  uint8_t unused[6];
  uint16_t crc;
};

struct Stored {
  uint8_t key;
  uint8_t range;
  uint16_t unused;
  uint32_t slot;
  int16_t avg, min, max;
  uint16_t crc;
};
static_assert(sizeof(Header) == FlashLog::RECORD_SIZE && sizeof(Stored) == FlashLog::RECORD_SIZE);

/// Checksum over everything before the crc field, which is last in both structs.
template<typename T> uint16_t checksum(const T &t) {
  return crc16(reinterpret_cast<const uint8_t *>(&t), sizeof(T) - sizeof(uint16_t));
}

bool erased(const Stored &record) {
  const auto *bytes = reinterpret_cast<const uint8_t *>(&record);
  return std::all_of(bytes, bytes + sizeof(record), [](uint8_t b) { return b == 0xFF; });
}
}  // namespace

uint16_t crc16(const uint8_t *data, size_t length) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < length; i++) {
    crc ^= static_cast<uint16_t>(data[i] << 8);
    for (int bit = 0; bit < 8; bit++) crc = static_cast<uint16_t>(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
  }
  return crc;
}

bool FlashLog::begin(const std::function<void(const HistoryRecord &)> &restore) {
  sectors_ = flash_.size() / SECTOR_SIZE;
  if (sectors_ < 2) {
    sectors_ = 0;
    return false;
  }
  struct Found {
    uint32_t sequence, sector;
  };
  std::vector<Found> found;
  for (uint32_t i = 0; i < sectors_; i++) {
    Header header;
    if (flash_.read(i * SECTOR_SIZE, &header, sizeof(header)) && header.magic == MAGIC && header.crc == checksum(header))
      found.push_back({header.sequence, i});
  }
  std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.sequence < b.sequence; });

  std::vector<Stored> records(RECORDS_PER_SECTOR);
  for (const Found &f : found) {
    if (!flash_.read(f.sector * SECTOR_SIZE + RECORD_SIZE, records.data(), RECORDS_PER_SECTOR * RECORD_SIZE)) continue;
    uint32_t used = 0;
    for (uint32_t i = 0; i < RECORDS_PER_SECTOR; i++) {
      const Stored &r = records[i];
      if (erased(r)) continue;
      used = i + 1;  // continue after the last record, even a damaged one
      if (r.crc == checksum(r)) restore({r.key, static_cast<Range>(r.range), r.slot, {r.avg, r.min, r.max}});
    }
    sector_ = f.sector;
    sequence_ = f.sequence;
    position_ = used;
  }
  return true;
}

bool FlashLog::start_sector_(uint32_t sector) {
  if (!flash_.erase_sector(sector * SECTOR_SIZE)) return false;
  Header header{MAGIC, sequence_ + 1, {}, 0};
  header.crc = checksum(header);
  if (!flash_.write(sector * SECTOR_SIZE, &header, sizeof(header))) return false;
  sector_ = sector;
  sequence_++;
  position_ = 0;
  return true;
}

bool FlashLog::flush() {
  if (sectors_ == 0) return false;
  size_t done = 0;
  bool ok = true;
  while (done < pending_.size()) {
    if (sequence_ == 0 || position_ >= RECORDS_PER_SECTOR) {
      if (!start_sector_(sequence_ == 0 ? 0 : (sector_ + 1) % sectors_)) {
        ok = false;
        break;
      }
    }
    const HistoryRecord &p = pending_[done];
    Stored record{p.key, static_cast<uint8_t>(p.range), 0, p.slot, p.point.avg, p.point.min, p.point.max, 0};
    record.crc = checksum(record);
    const uint32_t address = sector_ * SECTOR_SIZE + (position_ + 1) * RECORD_SIZE;
    position_++;  // never write the same place twice, even if this write fails
    if (!flash_.write(address, &record, sizeof(record))) {
      ok = false;
      break;
    }
    done++;
  }
  pending_.erase(pending_.begin(), pending_.begin() + done);
  return ok;
}

}  // namespace camper
