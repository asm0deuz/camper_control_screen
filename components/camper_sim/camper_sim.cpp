// camper_sim.cpp - see camper_sim.h. All values here are invented.
#include "camper_sim.h"

#ifdef USE_HOST

#include <cmath>
#include <cstdlib>

#include "esphome/core/hal.h"

namespace camper {

namespace {
using Q = Quantity;
using R = Role;
constexpr int64_t NOW = 1814104800;    // Sun 27/06/2027 16:00 local time: a summer day
constexpr uint32_t SETTLE_MS = 1100;   // two refreshes and the transfer of a graph
}  // namespace

ValueProbe *CamperSim::add_(ProbeInfo info, std::vector<Channel> channels, std::vector<double> values) {
  auto *kept = new std::vector<Channel>(std::move(channels));  // NOLINT: until the program ends
  auto *probe = new ValueProbe(info, *kept);                   // NOLINT
  registry_.add(probe, true);
  probes_.push_back({probe, std::move(values)});
  return probe;
}

void CamperSim::setup() {
  // The same probes, names and order as in packages/probes/.
  add_({1, "Batteries"}, {{"Leisure", Q::VOLTAGE, R::LEISURE_VOLTAGE, 5, 16, true}, {"Starter", Q::VOLTAGE, R::STARTER_VOLTAGE, 5, 16, true}}, {13.12, 12.68});
  add_({2, "EBL current"}, {{"EBL current", Q::CURRENT, R::NONE, -100, 100}}, {-3.4});
  add_({3, "Temperatures"}, {{"Inside", Q::TEMPERATURE, R::INSIDE_TEMPERATURE, -40, 80, true}, {"Outside", Q::TEMPERATURE, R::OUTSIDE_TEMPERATURE, -40, 80, true}}, {23.4, 27.8});
  add_({4, "Fresh water"}, {{"Fresh water", Q::LEVEL, R::FRESH_LEVEL, 0, 100, true}}, {67});
  add_({5, "Waste water"}, {{"Waste full", Q::CONTACT, R::WASTE_FULL, 0, 1, true}}, {0});
  add_({6, "GPS"}, {{"Latitude", Q::LATITUDE, R::POSITION_LATITUDE, -90, 90, false, false}, {"Longitude", Q::LONGITUDE, R::POSITION_LONGITUDE, -180, 180, false, false}, {"Speed", Q::SPEED, R::GPS_SPEED, 0, 200, false, false}, {"Satellites", Q::COUNT, R::NONE, 0, 60, false, false}}, {45.83260, 6.86520, 0, 11});
  add_({7, "Gas", Transport::BLUETOOTH}, {{"Gas", Q::LEVEL, R::GAS_LEVEL, 0, 100, true}, {"Sensor battery", Q::LEVEL, R::NONE, 0, 100, false, false}}, {54, 88});
  add_({8, "Solar MPPT", Transport::BLUETOOTH}, {{"Solar power", Q::POWER, R::SOLAR_POWER, 0, 2000, true}, {"Yield today", Q::ENERGY, R::SOLAR_YIELD_TODAY, 0, 50}, {"Voltage", Q::VOLTAGE, R::NONE, 0, 70}, {"Current", Q::CURRENT, R::NONE, -10, 100}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {186, 0.62, 13.21, 14.1, 4});
  add_({9, "Orion charger", Transport::BLUETOOTH}, {{"Input", Q::VOLTAGE, R::NONE, 0, 40}, {"Output", Q::VOLTAGE, R::NONE, 0, 40}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {12.66, 13.12, 0});
  add_({10, "Phoenix", Transport::BLUETOOTH}, {{"AC power", Q::POWER, R::NONE, 0, 5000}, {"AC voltage", Q::VOLTAGE, R::NONE, 0, 260}, {"Battery", Q::VOLTAGE, R::NONE, 0, 40}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {42, 230.1, 13.08, 9});
  settings_.begin();
  registry_.begin();
  fill_history_();

  server_.state.main_known = server_.state.main_on = true;
  server_.state.wifi = server_.state.mqtt = true;
  server_.state.firmware = "0.1.0";

  UiHooks hooks;
  hooks.version = "0.1.0";
  hooks.can_deep_sleep = true;
  hooks.epoch = [] { return NOW; };
  hooks.update_screen = [] {};
  ui_ = new Ui(model_, hooks);  // NOLINT: until the program ends
  ui_->begin(lvgl_->get_screen_active());

  const HistoryKey leisure = history_key(1, 0), solar = history_key(8, 0), yield = history_key(8, 1);
  steps_ = {
      {"01-home", [this] { ui_->show(Page::HOME); }},
      {"02-energy", [this] { ui_->show(Page::ENERGY); }},
      {"03-battery-hour", [=, this] { ui_->show_graph(leisure, Range::HOUR); }},
      {"04-battery-day", [=, this] { ui_->show_graph(leisure, Range::DAY); }},
      {"05-battery-month", [=, this] { ui_->show_graph(leisure, Range::MONTH); }},
      {"06-solar-week", [=, this] { ui_->show_graph(solar, Range::WEEK); }},
      {"07-solar-per-day", [=, this] { ui_->show_graph(yield, Range::DAILY_YIELD); }},
      {"08-gps", [this] { ui_->show(Page::GPS); }},
      {"09-settings", [this] { ui_->show(Page::SETTINGS); }},
      {"10-probes", [this] { ui_->show(Page::PROBES); }},
      {"11-probe", [this] { ui_->show_probe(1); }},
      {"12-power", [this] { ui_->show(Page::POWER); }},
      {"13-features", [this] { ui_->show(Page::FEATURES); }},
      {"14-confirm-pump", [this] { press_("Water pump"); }},
      {"15-pump-enabled", [this] { press_("Yes, fitted"); }},
      {"16-clock", [this] { ui_->show(Page::CLOCK); }},
      {"17-updates", [this] { ui_->show(Page::UPDATES); }},
      {"18-alarms-and-faults",
       [this] {
         probes_[4].values = {1};        // waste tank full
         probes_[6].values = {12, 88};   // gas low
         probes_[2].values = {23.4, NAN};  // broken outside probe
         registry_.set_enabled(9, false);
         ui_->show(Page::HOME);
       }},
      {"19-pump-running", [this] { press_("Water pump"); }},
      {"20-link-lost", [this] { silent_ = true; }},
  };
}

// 31 days of measurements, one per minute, as the I/O node would have taken them.
void CamperSim::fill_history_() {
  constexpr int MINUTES = 31 * 1440;
  double charge = 0.7, produced = 0;  // battery between 0 and 1; kWh today
  for (int i = 0; i < MINUTES; i++) {
    const int64_t t = NOW - static_cast<int64_t>(MINUTES - 1 - i) * 60;
    const DateTime local = local_time(t, 1);
    const double hour = local.hour + local.minute / 60.0;
    const double clouds = 0.55 + 0.45 * std::sin(local.day * 2.1);  // differs from day to day
    const double sun = std::max(0.0, std::sin((hour - 6) / 15 * M_PI)) * (hour > 6 && hour < 21 ? 1 : 0);
    const double solar = 240 * sun * clouds * (0.92 + 0.08 * std::sin(i * 0.7));
    if (hour == 0) produced = 0;
    produced += solar / 60000;
    const double load = (hour > 18 && hour < 23 ? 70 : 18) + (i % 47 == 0 ? 120 : 0);
    charge = std::clamp(charge + (solar - load) / 60 / 1200, 0.1, 1.0);
    const double volts = 12.1 + 0.9 * charge + solar / 900 - load / 700;
    // Two gaps: the panel was without power on day 12, and for 3 hours last night.
    if ((i > 12 * 1440 && i < 13 * 1440) || (i > MINUTES - 700 && i < MINUTES - 520)) continue;
    history_.sample(history_key(1, 0), Q::VOLTAGE, volts, t);
    history_.sample(history_key(8, 0), Q::POWER, solar, t);
    history_.sample(history_key(8, 1), Q::ENERGY, produced, t);
    history_.set_daily(history_key(8, 1), Q::ENERGY, static_cast<int32_t>((t + utc_offset(t, 1)) / 86400), produced);
  }
}

// Takes the place of the RS485 cable.
void CamperSim::exchange_(uint32_t now) {
  if (silent_) return;
  const auto request = model_.next(now);
  if (!request) return;
  if (request->is_command()) {
    if (server_.write(request->address, request->command, now)) {
      model_.on_response({}, now);
    } else {
      model_.on_failure(true, now);
    }
    return;
  }
  std::vector<uint16_t> answer(request->count);
  if (server_.read(request->address, request->count, answer.data(), now)) {
    model_.on_response(answer, now);
  } else {
    model_.on_failure(true, now);
  }
}

void CamperSim::press_(const std::string &text) {
  std::function<bool(lv_obj_t *)> search = [&](lv_obj_t *obj) {
    if (lv_obj_check_type(obj, &lv_label_class) && text == lv_label_get_text(obj)) {
      for (lv_obj_t *o = obj; o != nullptr; o = lv_obj_get_parent(o)) {
        if (!lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) continue;
        lv_obj_send_event(o, LV_EVENT_CLICKED, nullptr);
        return true;
      }
    }
    for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
      if (search(lv_obj_get_child(obj, i))) return true;
    return false;
  };
  if (!search(lv_layer_top()) && !search(lvgl_->get_screen_active())) {
    printf("SIMULATOR ERROR: no button \"%s\"\n", text.c_str());
    exit(1);
  }
}

void CamperSim::loop() {
  const uint32_t now = esphome::millis();
  for (auto &s : probes_)
    for (uint8_t c = 0; c < s.values.size(); c++) s.probe->set_value(c, s.values[c], now);
  server_.state.epoch = NOW;
  server_.state.alarms = AlarmMonitor().update(registry_, settings_, false, now);
  pump_.set_feature(settings_.get(SettingId::PUMP_FEATURE) != 0);
  pump_.set_time_limit(settings_.get(SettingId::PUMP_TIMEOUT_MIN) * 60000);
  exchange_(now);
  ui_->tick(now);

  if (steps_.empty()) exit(0);
  if (!model_.ready()) return;
  if (!prepared_) {
    steps_.front().prepare();
    prepared_ = true;
    step_ms_ = now;
  } else if (now - step_ms_ >= (silent_ ? ScreenModel::LINK_TIMEOUT_MS + SETTLE_MS : SETTLE_MS)) {
    display_->take_snapshot((steps_.front().name + ".bmp").c_str());
    steps_.pop_front();
    prepared_ = false;
  }
}

}  // namespace camper

#endif  // USE_HOST
