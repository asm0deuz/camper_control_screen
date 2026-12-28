// read_plan.cpp - see read_plan.h.
#include "read_plan.h"

namespace camper {

uint32_t interval_ms(const Settings &settings, Schedule schedule) {
  constexpr uint32_t SECOND = 1000, MINUTE = 60000;
  switch (schedule) {
    case Schedule::TANK: return settings.effective(SettingId::TANK_INTERVAL_MIN) * MINUTE;
    case Schedule::BLUETOOTH: return settings.effective(SettingId::BLE_INTERVAL_MIN) * MINUTE;
    case Schedule::GPS: return settings.effective(SettingId::GPS_PARKED_MIN) * MINUTE;
    case Schedule::GAS: return settings.effective(SettingId::GAS_INTERVAL_MIN) * MINUTE;
    default: return settings.effective(SettingId::WIRED_INTERVAL_S) * SECOND;
  }
}

void ReadPlan::apply(const Settings &settings) {
  // One missed reading is normal, for example a lost Bluetooth message. Two and a
  // half intervals without a value is not. The minute covers short intervals.
  for (auto &e : entries_) e.probe->set_stale_ms(interval_ms(settings, e.schedule) / 2 * 5 + 60000);
}

void ReadPlan::restart() {
  for (auto &e : entries_) e.started = false;
  scanned_ = false;
}

// One scan hears all devices, so the probe with the shortest interval decides, and the
// others get a new value for free.
bool ReadPlan::scan_due_(uint32_t now_ms, const Settings &settings) const {
  for (const auto &e : entries_) {
    if (!e.probe->running() || e.probe->info().transport != Transport::BLUETOOTH) continue;
    if (!scanned_ || now_ms - scan_ms_ >= interval_ms(settings, e.schedule)) return true;
  }
  return false;
}

bool ReadPlan::tick(uint32_t now_ms, bool display_on, const Settings &settings) {
  if (display_on && !display_on_) restart();
  display_on_ = display_on;
  for (auto &e : entries_) e.probe->set_live(display_on);

  for (auto &e : entries_) {
    if (e.schedule == Schedule::GPS || e.probe->info().transport == Transport::BLUETOOTH) continue;
    if (e.started && now_ms - e.last_ms < interval_ms(settings, e.schedule)) continue;
    e.started = true;
    e.last_ms = now_ms;
    e.probe->request();
    return false;
  }

  if (!scan_due_(now_ms, settings)) return false;
  scanned_ = true;
  scan_ms_ = now_ms;
  // Most devices broadcast. Those that must be connected to wait for the scan to end.
  for (auto &e : entries_) {
    if (e.probe->info().transport == Transport::BLUETOOTH) e.probe->request();
  }
  return true;
}

}  // namespace camper
