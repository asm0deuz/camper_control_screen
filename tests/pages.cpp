// pages.cpp - shows every page to a simulated display and writes down what it was sent.
//
// Run by ./test.sh --screenshots; tests/render_pages.py turns the output into pictures.
// Each page is written twice: the changes really sent, and the commands for a complete
// drawing. Both must give the same picture. All values here are invented.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "alarms.h"
#include "fake_nextion.h"
#include "fakes.h"
#include "panel_display.h"

using namespace camper;
using Q = Quantity;
using R = Role;

namespace {
constexpr int64_t NOW = 1814104800;  // Sun 27/06/2027 16:00 local time: a summer day

struct Simulator {
  Simulator() {
    // The same probes, names and order as in packages/probes/.
    add({11, "PowerUrus", Transport::BLUETOOTH}, {{"Battery level", Q::LEVEL, R::BATTERY_LEVEL, 0, 100, true}, {"Current", Q::CURRENT, R::NONE, -500, 500}, {"Net power", Q::POWER, R::NONE, -8000, 8000, true}, {"Voltage", Q::VOLTAGE, R::NONE, 5, 16}, {"Remaining", Q::CHARGE, R::NONE, 0, 2000}, {"Time to empty", Q::DURATION, R::NONE, 0, 1100, false, false}, {"Temperature", Q::TEMPERATURE, R::NONE, -40, 100}, {"State", Q::STATE, R::NONE, 0, 2000, false, false}}, {78, 9.3, 122, 13.12, 81.9, 0, 24, 1001});
    add({1, "Batteries"}, {{"Leisure", Q::VOLTAGE, R::LEISURE_VOLTAGE, 5, 16, true}, {"Starter", Q::VOLTAGE, R::STARTER_VOLTAGE, 5, 16, true}}, {13.12, 12.68});
    add({2, "EBL current"}, {{"EBL current", Q::CURRENT, R::NONE, -100, 100}}, {-3.4});
    add({3, "Temperatures"}, {{"Inside", Q::TEMPERATURE, R::INSIDE_TEMPERATURE, -40, 80, true}, {"Outside", Q::TEMPERATURE, R::OUTSIDE_TEMPERATURE, -40, 80, true}}, {23.4, 27.8});
    add({4, "Fresh water"}, {{"Fresh water", Q::LEVEL, R::FRESH_LEVEL, 0, 100, true}}, {67});
    add({5, "Waste water"}, {{"Waste water", Q::LEVEL, R::WASTE_LEVEL, 0, 100, true}}, {50});
    add({6, "GPS"}, {{"Latitude", Q::LATITUDE, R::POSITION_LATITUDE, -90, 90, false, false}, {"Longitude", Q::LONGITUDE, R::POSITION_LONGITUDE, -180, 180, false, false}, {"Speed", Q::SPEED, R::GPS_SPEED, 0, 200, false, false}, {"Satellites", Q::COUNT, R::NONE, 0, 60, false, false}}, {45.83260, 6.86520, 0, 11});
    add({7, "Gas", Transport::BLUETOOTH}, {{"Gas", Q::LEVEL, R::GAS_LEVEL, 0, 100, true}, {"Sensor battery", Q::LEVEL, R::NONE, 0, 100, false, false}}, {54, 88});
    add({8, "Solar MPPT", Transport::BLUETOOTH}, {{"Solar power", Q::POWER, R::SOLAR_POWER, 0, 2000, true}, {"Yield today", Q::ENERGY, R::SOLAR_YIELD_TODAY, 0, 50}, {"Voltage", Q::VOLTAGE, R::NONE, 0, 70}, {"Current", Q::CURRENT, R::NONE, -10, 100}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {186, 0.62, 13.21, 14.1, 4});
    add({9, "Orion Smart", Transport::BLUETOOTH}, {{"Input", Q::VOLTAGE, R::NONE, 0, 40}, {"Output", Q::VOLTAGE, R::NONE, 0, 40}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {12.66, 13.12, 0});
    add({10, "Phoenix", Transport::BLUETOOTH}, {{"AC power", Q::POWER, R::NONE, 0, 5000}, {"AC voltage", Q::VOLTAGE, R::NONE, 0, 260}, {"Battery", Q::VOLTAGE, R::NONE, 0, 40}, {"State", Q::STATE, R::NONE, 0, 255, false, false}}, {42, 230.1, 13.08, 9});
    registry.begin();
    fill_history();
    panel.state.epoch = NOW;
    panel.state.main_known = panel.state.main_on = true;
    panel.state.wifi = panel.state.mqtt = true;
    panel.state.firmware = "0.2.0";
  }

  void add(ProbeInfo info, std::vector<Channel> list, std::vector<double> v) {
    channels.push_back(std::make_unique<std::vector<Channel>>(std::move(list)));
    probes.push_back(std::make_unique<ValueProbe>(info, *channels.back()));
    registry.add(probes.back().get());
    values.push_back(std::move(v));
  }

  // 31 days of measurements, one per minute, as the panel would have taken them.
  void fill_history() {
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
      history.sample(history_key(1, 0), Q::VOLTAGE, volts, t);
      history.sample(history_key(11, 2), Q::POWER, solar - load, t);
      history.sample(history_key(8, 0), Q::POWER, solar, t);
      history.sample(history_key(8, 1), Q::ENERGY, produced, t);
      history.set_daily(history_key(8, 1), Q::ENERGY, static_cast<int32_t>((t + utc_offset(t, 1)) / 86400), produced);
    }
  }

  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now < end; now += 20) {
      for (size_t p = 0; p < probes.size(); p++)
        for (uint8_t c = 0; c < values[p].size(); c++) probes[p]->set_value(c, values[p][c], now);
      panel.state.alarms = AlarmMonitor().update(registry, settings, now);
      pump.set_feature(settings.get(SettingId::PUMP_FEATURE) != 0);
      display.tick(now);
      nextion.work();
      while (!nextion.out.empty()) {
        const uint8_t b = nextion.out.front();
        nextion.out.pop_front();
        display.receive(b, now);
      }
    }
  }

  /// Touch the middle of a text on the page.
  void tap(const std::string &text) {
    for (const auto &r : display.ui().build(now).regions) {
      for (const auto &i : r.items) {
        if (i.text != text) continue;
        const int x = i.rect.x + i.rect.w / 2, y = i.rect.y + i.rect.h / 2;
        nextion.touch(x, y, true);
        run(100);
        nextion.touch(x, y, false);
        return run(100);
      }
    }
    fprintf(stderr, "No \"%s\" on this page\n", text.c_str());
    exit(1);
  }

  void save(const char *name) {
    run(2500);  // the busiest graph takes over a second
    printf("#page %s\n", name);
    for (const auto &c : nextion.log) printf("%s\n", c.c_str());
    nextion.log.clear();
    printf("#full\n");
    for (const auto &c : draw_commands(nullptr, display.ui().build(now), theme::PAGE)) printf("%s\n", c.c_str());
    if (display.link().errors() || nextion.overflowed) {
      fprintf(stderr, "%s: the display refused a command\n", name);
      exit(1);
    }
  }

  uint32_t now = 1000;
  FakeStorage storage;
  std::vector<std::unique_ptr<std::vector<Channel>>> channels;
  std::vector<std::unique_ptr<ValueProbe>> probes;
  std::vector<std::vector<double>> values;
  ProbeRegistry registry{storage};
  Settings settings{storage};
  HistoryStore history;
  PumpOutput pump{[](bool) {}};
  Panel panel{registry, settings, history, pump};
  FakeNextion nextion;
  PanelDisplay display{panel, [this](const std::string &s) { nextion.write(s); }, 1000};
};
}  // namespace

int main() {
  Simulator s;
  Ui &ui = s.display.ui();
  const HistoryKey leisure = history_key(1, 0), solar = history_key(8, 0), yield = history_key(8, 1);
  s.save("01-home");
  s.tap("Energy");
  s.save("02-energy");
  ui.show_graph(leisure, Range::HOUR);
  s.save("03-battery-hour");
  ui.show_graph(leisure, Range::DAY);
  s.save("04-battery-day");
  s.nextion.touch(600, 250, true);
  s.nextion.touch(600, 250, false);
  s.save("05-battery-day-touched");
  ui.show_graph(leisure, Range::MONTH);
  s.save("06-battery-month");
  ui.show_graph(solar, Range::WEEK);
  s.save("07-solar-week");
  ui.show_graph(yield, Range::DAILY_YIELD);
  s.save("08-solar-per-day");
  s.tap("GPS");
  s.save("09-gps");
  s.tap("Settings");
  s.save("10-settings");
  s.tap("Probes");
  s.save("11-probes");
  ui.show_probe(1);
  s.save("12-probe");
  ui.show(Page::POWER);
  s.save("13-power");
  s.tap("Down");
  s.save("14-power-2");
  s.tap("Down");
  s.save("14-power-3");
  ui.show(Page::FEATURES);
  s.save("15-features");
  s.tap("Water pump");
  s.save("16-confirm-pump");
  s.tap("Yes, fitted");
  ui.show(Page::CLOCK);
  s.save("17-clock");
  ui.show(Page::UPDATES);
  s.panel.state.update = UpdateState::AVAILABLE;
  s.panel.state.new_firmware = "0.3.0";
  s.save("18-updates");
  s.values[5] = {100};        // waste tank full
  s.values[7] = {12, 88};     // gas low
  s.values[3] = {23.4, NAN};  // broken outside probe
  s.registry.set_enabled(9, false);
  s.run(500);  // the warning appears and moves the buttons down
  s.tap("Home");
  s.save("19-warnings");
  s.tap("Water pump");
  s.save("20-pump-running");
  ui.show(Page::POWER);
  s.save("21-power-with-warnings");
  ui.show_graph(leisure, Range::DAY);
  s.save("22-graph-with-warnings");
  ui.show(Page::ENERGY);
  s.save("23-energy-with-warnings");
  ui.show_graph(history_key(11, 2), Range::DAY);
  s.save("24-net-power");
  ui.show_probe(11);
  s.save("25-powerurus");
  s.panel.wifi.on_search = [] { return true; };
  s.panel.wifi.on_connect = [](const WifiLogin &) {};
  s.panel.wifi.on_save = [](const WifiLogin &) {};
  ui.show(Page::WIFI);
  s.panel.wifi.tick(s.now, "");
  s.panel.wifi.found({{"Hymer router", -48, true}, {"Camping Les Pins", -66, false}, {"Bistro", -80, true}});
  s.save("26-wifi");
  s.tap("Down");
  s.save("27-wifi-2");
  s.tap("Up");
  s.tap("Hymer router");
  s.tap("c");
  s.save("28-wifi-password");
  for (int i = 0; i < 62; i++) s.tap("w");  // the longest password
  s.tap("Shift");
  s.save("29-wifi-capitals");
  s.tap("123");
  s.save("30-wifi-digits");
  s.tap("#+=");
  s.save("31-wifi-symbols");
  s.tap("Connect");
  s.save("32-wifi-connecting");
  s.panel.wifi.tick(s.now + 60000, "");
  s.save("33-wifi-failed");
}
