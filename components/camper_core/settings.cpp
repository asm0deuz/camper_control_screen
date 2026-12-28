// settings.cpp - the settings table and its rules. See settings.h.
#include "settings.h"

#include <algorithm>
#include <climits>

namespace camper {

namespace {
using P = SettingPage;
using F = SettingFormat;
using R = SaverRule;

// More than 1 minute between scans thins out the last-hour graph; the menu says so.
constexpr int32_t BLE_CHOICES[] = {1, 2, 5, 15};
constexpr int32_t GAS_CHOICES[] = {5, 15, 30, 60, 120, 240};

// Order must follow SettingId. Columns: label, unit, page, format, default, min,
// max, step, choices, saver rule, saver value.
constexpr SettingInfo TABLE[] = {
    {"Brightness", "%", P::POWER, F::NUMBER, 70, 10, 100, 10, {}, R::AT_MOST, 40},
    {"Dim at night", "", P::POWER, F::ON_OFF, 1, 0, 1, 1, {}},
    {"Night brightness", "%", P::POWER, F::NUMBER, 20, 5, 100, 5, {}, R::AT_MOST, 20},
    {"Night starts", "", P::POWER, F::CLOCK_TIME, 22 * 60, 0, 1425, 15, {}},
    {"Night ends", "", P::POWER, F::CLOCK_TIME, 7 * 60, 0, 1425, 15, {}},
    // There is deliberately no "never": a forgotten screen would drain the battery.
    {"Screen off after", "s", P::POWER, F::NUMBER, 60, 15, 600, 15, {}, R::AT_MOST, 30},
    {"Off sooner without 12V", "", P::POWER, F::ON_OFF, 1, 0, 1, 1, {}, R::AT_LEAST, 1},
    {"Bluetooth scan every", "min", P::POWER, F::NUMBER, 1, 1, 15, 1, BLE_CHOICES, R::AT_LEAST, 15},
    {"Read tanks every", "min", P::POWER, F::NUMBER, 15, 1, 60, 1, {}, R::AT_LEAST, 60},
    // Saver uses 4 h instead of the 24 h maximum, so the camper can still be found.
    {"GPS when parked", "min", P::POWER, F::NUMBER, 30, 5, 1440, 5, {}, R::AT_LEAST, 240},
    {"GPS when moving", "min", P::POWER, F::NUMBER, 2, 1, 15, 1, {}, R::AT_LEAST, 15},
    {"Send to phone every", "min", P::POWER, F::NUMBER, 5, 1, 60, 1, {}, R::AT_LEAST, 60},
    {"Low battery saving", "", P::POWER, F::ON_OFF, 1, 0, 1, 1, {}},
    // Only used while the battery itself does not report its level. The voltage of a
    // lithium battery hardly drops before it is nearly empty: at 12.0 V it is late.
    {"Low battery voltage", "V", P::POWER, F::MILLIVOLT, 12000, 10000, 14000, 100, {}},
    // Off by default: no pump is fitted today.
    {"Water pump", "", P::FEATURES, F::ON_OFF, 0, 0, 1, 1, {}},
    {"Pump stops after", "min", P::FEATURES, F::NUMBER, 10, 1, 60, 1, {}},
    // Off by default for privacy: the broker provider can see what is sent.
    {"Send location", "", P::FEATURES, F::ON_OFF, 0, 0, 1, 1, {}},
    {"Time zone", "", P::CLOCK, F::TIME_ZONE, 1, 0, 4, 1, {}},
    {"Install automatically", "", P::UPDATES, F::ON_OFF, 0, 0, 1, 1, {}},
    {"Frost warning", "", P::FEATURES, F::ON_OFF, 1, 0, 1, 1, {}},
    {"Low gas below", "%", P::FEATURES, F::NUMBER, 20, 5, 50, 5, {}},
    {"Low battery level", "%", P::POWER, F::NUMBER, 20, 5, 50, 5, {}},
    // A bottle empties slowly. The gas is also read whenever the display turns on.
    {"Read gas every", "min", P::POWER, F::NUMBER, 60, 5, 240, 5, GAS_CHOICES, R::AT_LEAST, 120},
    // Voltages, EBL current and wired temperatures. At most 60 s: the graphs store a point
    // per minute. No saver rule, because these readings use next to nothing.
    {"Read wired every", "s", P::POWER, F::NUMBER, 10, 5, 60, 5, {}},
};
static_assert(sizeof(TABLE) / sizeof(TABLE[0]) == SETTING_COUNT, "one row per SettingId");

/// The more economical of two values, following the setting's rule.
int32_t economical(SettingId id, int32_t value) {
  const SettingInfo &info = setting_info(id);
  if (info.rule == R::AT_LEAST) return std::max(value, info.saver_value);
  if (info.rule == R::AT_MOST) return std::min(value, info.saver_value);
  return value;
}
}  // namespace

const SettingInfo &setting_info(SettingId id) { return TABLE[static_cast<size_t>(id)]; }

bool setting_valid(SettingId id, int32_t value) {
  if (static_cast<size_t>(id) >= SETTING_COUNT) return false;
  const SettingInfo &info = setting_info(id);
  if (value < info.min || value > info.max) return false;
  return info.choices.empty() || std::find(info.choices.begin(), info.choices.end(), value) != info.choices.end();
}

int32_t setting_step(SettingId id, int32_t value, int direction) {
  const SettingInfo &info = setting_info(id);
  if (!info.choices.empty()) {
    auto it = std::find(info.choices.begin(), info.choices.end(), value);
    if (it == info.choices.end()) return info.default_value;
    if (direction > 0) return it + 1 == info.choices.end() ? value : *(it + 1);
    return it == info.choices.begin() ? value : *(it - 1);
  }
  return std::clamp(value + (direction > 0 ? info.step : -info.step), info.min, info.max);
}

void Settings::set_defaults_() {
  for (size_t i = 0; i < SETTING_COUNT; i++) values_[i] = TABLE[i].default_value;
}

void Settings::begin() {
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    auto saved = storage_.load(KEY_SETTING + i);
    if (saved && setting_valid(id, *saved)) values_[i] = *saved;
  }
}

bool Settings::set(SettingId id, int32_t value) {
  if (!setting_valid(id, value)) return false;
  int32_t &current = values_[static_cast<size_t>(id)];
  if (current != value) {  // only write flash on a real change
    current = value;
    storage_.save(KEY_SETTING + static_cast<uint32_t>(id), value);
  }
  return true;
}

int32_t Settings::effective(SettingId id) const {
  const int32_t value = get(id);
  return low_battery_ ? economical(id, value) : value;
}

// Presets only touch settings that have a saver rule. Personal choices on the same
// page, such as the night hours and the low battery voltage, must survive a preset.
void Settings::apply_preset(Preset preset) {
  if (preset == Preset::CUSTOM) return;
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const SettingInfo &info = TABLE[i];
    if (info.rule == R::KEEP) continue;
    set(static_cast<SettingId>(i), preset == Preset::SAVER ? info.saver_value : info.default_value);
  }
}

void Settings::restore_defaults(SettingPage page) {
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    if (TABLE[i].page == page) set(static_cast<SettingId>(i), TABLE[i].default_value);
  }
}

Preset Settings::preset() const {
  bool normal = true, saver = true;
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const SettingInfo &info = TABLE[i];
    if (info.rule == R::KEEP) continue;
    normal &= values_[i] == info.default_value;
    saver &= values_[i] == info.saver_value;
  }
  return normal ? Preset::NORMAL : saver ? Preset::SAVER : Preset::CUSTOM;
}

}  // namespace camper
