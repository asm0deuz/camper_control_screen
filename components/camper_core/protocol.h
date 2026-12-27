// protocol.h - the Modbus register layout shared by the I/O node and the screen.
//
// Used by: both nodes. IoServer (I/O node) fills registers, ScreenModel (screen)
// reads them back. Both use the helpers here, so they cannot disagree.
// docs/modbus-map.md describes the same layout for people.
//
// Increase PROTOCOL_VERSION at every change that an older node would misread. The
// screen then shows a warning instead of wrong values.
#pragma once

#include <cstdint>
#include <span>
#include <string>

#include "gps_logic.h"
#include "probe.h"

namespace camper::protocol {

inline constexpr uint16_t MAGIC = 0xCA47;
inline constexpr uint16_t PROTOCOL_VERSION = 1;
inline constexpr uint8_t MODBUS_ADDRESS = 1;

/// Highest number of registers in one Modbus read, fixed by the Modbus standard.
inline constexpr uint16_t MAX_READ = 125;

// ---------------------------------------------------------------- overview ---
inline constexpr uint16_t REG_OVERVIEW = 0x0000;
enum OverviewRegister : uint16_t {
  OV_MAGIC = 0,
  OV_VERSION,
  OV_REVISION,       // changes when a probe is switched on or off
  OV_CHANNEL_COUNT,  // rows in the channel tables
  OV_FLAGS,          // see OverviewFlag
  OV_ALARMS,         // see alarms.h
  OV_EPOCH = 6,      // UTC, 2 registers; 0 = time unknown
  OV_PUMP_REMAINING = 8,  // s
  OV_UPDATE_STATE,        // see UpdateState
  OV_FIRMWARE,            // 8 registers, text
  OV_NEW_FIRMWARE = 18,   // 8 registers, text; empty = none
  OV_COUNT = 26,
};
enum OverviewFlag : uint16_t {
  FLAG_MAIN_ON = 1 << 0,       // 12V main is on
  FLAG_MAIN_KNOWN = 1 << 1,    // the main input has been read
  FLAG_PUMP_FEATURE = 1 << 2,
  FLAG_PUMP_ON = 1 << 3,
  FLAG_LOW_BATTERY = 1 << 4,   // low-battery saving is active
  FLAG_WIFI = 1 << 5,
  FLAG_MQTT = 1 << 6,          // connected to the broker
  FLAG_DEV_UPLOAD = 1 << 7,    // development upload is open
};
enum class UpdateState : uint16_t { NONE = 0, AVAILABLE = 1, INSTALLING = 2, FAILED = 3, REFUSED = 4 };

// ----------------------------------------------------------- channel tables ---
// Values change constantly, descriptions almost never, so they are separate tables.
inline constexpr uint16_t MAX_ROWS = 64;

inline constexpr uint16_t REG_VALUES = 0x0100;  // MAX_ROWS rows of VALUE_ROW registers
enum ValueRegister : uint16_t {
  VAL_STATUS = 0,  // see Status in probe.h
  VAL_AGE,         // s, 0xFFFF = never
  VAL_VALUE = 2,   // 2 registers, signed, see to_wire()
  VAL_OFFSET = 4,  // 2 registers, signed, 0.001 units
};
inline constexpr uint16_t VALUE_ROW = 6;
inline constexpr uint16_t ROWS_PER_READ = MAX_READ / VALUE_ROW;

inline constexpr uint16_t REG_DESCRIPTIONS = 0x0400;  // MAX_ROWS rows of DESCRIPTION_ROW
enum DescriptionRegister : uint16_t {
  DESC_KEY = 0,       // history key: probe id and channel
  DESC_KIND,          // quantity in the high byte, role in the low byte
  DESC_FLAGS,         // see DescriptionFlag
  DESC_PROBE = 3,     // 10 registers, text
  DESC_CHANNEL = 13,  // 8 registers, text
};
enum DescriptionFlag : uint16_t {
  DESC_ENABLED = 1 << 0,
  DESC_ON_HOME = 1 << 1,
  DESC_HISTORY = 1 << 2,
  DESC_BLUETOOTH = 1 << 3,
};
inline constexpr uint16_t DESCRIPTION_ROW = 21;
inline constexpr uint16_t PROBE_NAME_REGS = 10;
inline constexpr uint16_t CHANNEL_NAME_REGS = 8;

// ----------------------------------------------------------------- settings ---
inline constexpr uint16_t REG_SETTINGS = 0x0A00;  // 2 registers per setting, signed

// ------------------------------------------------------------------ history ---
// Select with Command::SELECT_HISTORY, then read the header and the points.
inline constexpr uint16_t REG_HISTORY = 0x1000;
enum HistoryRegister : uint16_t {
  HIST_KEY = 0,
  HIST_RANGE,
  HIST_COUNT,
  HIST_END = 3,  // UTC time of the newest point, 2 registers
  HIST_POINTS = 8,  // 3 registers per point: average, minimum, maximum
};

// ----------------------------------------------------------------- commands ---
// Written in one go as 4 registers: command, argument a, argument b (2 registers).
inline constexpr uint16_t REG_COMMAND = 0x0C00;
inline constexpr uint16_t COMMAND_REGS = 4;
enum class Command : uint16_t {
  NONE = 0,
  SET_PROBE_ENABLED = 1,  // a = probe id, b = 0 or 1
  SET_OFFSET = 2,         // a = history key, b = offset in 0.001 units
  SET_SETTING = 3,        // a = setting id, b = value
  SET_PUMP = 4,           // b = 0 or 1
  SCREEN_SLEEPS = 5,      // the screen will stop polling on purpose
  SELECT_HISTORY = 6,     // a = history key, b = range
  SET_TIME = 7,           // b = UTC time as unsigned number
  APPLY_PRESET = 8,       // b = preset
  RESTORE_DEFAULTS = 9,   // b = settings page
  CHECK_UPDATE = 10,
  INSTALL_UPDATE = 11,
  DEV_UPLOAD = 12,        // b = 0 or 1
  REFRESH = 13,           // read all probes now
};

// ------------------------------------------------------------------ helpers ---
/// Convert a value to the 32 bit number sent over Modbus: 1e-7 degree for
/// positions, 0.001 of the unit for everything else. NaN is sent as 0; the
/// status register tells that it is not a value.
inline int32_t to_wire(double value, Quantity q) {
  if (std::isnan(value)) return 0;
  if (q == Quantity::LATITUDE || q == Quantity::LONGITUDE) return degrees_to_e7(value);
  return static_cast<int32_t>(std::llround(std::fmin(std::fmax(value * 1000.0, -2147483647.0), 2147483647.0)));
}
inline double from_wire(int32_t wire, Quantity q) {
  return q == Quantity::LATITUDE || q == Quantity::LONGITUDE ? e7_to_degrees(wire) : wire / 1000.0;
}

/// Store a 32 bit number in two registers, high half first.
inline void put32(std::span<uint16_t> regs, size_t at, uint32_t value) {
  regs[at] = static_cast<uint16_t>(value >> 16);
  regs[at + 1] = static_cast<uint16_t>(value);
}
inline uint32_t get32(std::span<const uint16_t> regs, size_t at) {
  return static_cast<uint32_t>(regs[at]) << 16 | regs[at + 1];
}

/// Store text in count registers, two bytes each, padded with zeros. Text that is
/// too long is cut off, never in the middle of a UTF-8 character.
inline void put_text(std::span<uint16_t> regs, size_t at, size_t count, const char *text) {
  std::string s = text ? text : "";
  if (s.size() > count * 2) {
    size_t cut = count * 2;
    while (cut > 0 && (static_cast<uint8_t>(s[cut]) & 0xC0) == 0x80) cut--;
    s.resize(cut);
  }
  s.resize(count * 2, '\0');
  for (size_t i = 0; i < count; i++)
    regs[at + i] = static_cast<uint16_t>(static_cast<uint8_t>(s[2 * i]) << 8 | static_cast<uint8_t>(s[2 * i + 1]));
}
inline std::string get_text(std::span<const uint16_t> regs, size_t at, size_t count) {
  std::string s;
  for (size_t i = 0; i < count; i++) {
    for (const char c : {static_cast<char>(regs[at + i] >> 8), static_cast<char>(regs[at + i] & 0xFF)}) {
      if (c == '\0') return s;
      s += c;
    }
  }
  return s;
}

}  // namespace camper::protocol
