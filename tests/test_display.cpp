// Tests of the display: drawing commands, the serial conversation, pages and touches.
#include <gtest/gtest.h>

#include <memory>

#include "display_text.h"
#include "fake_nextion.h"
#include "fakes.h"
#include "panel_display.h"

using namespace camper;

// ---- Drawing -----------------------------------------------------------------

TEST(Scene, CommandsFollowTheInstructionSet) {
  EXPECT_EQ(rgb(0xFFFFFF), 65535);
  EXPECT_EQ(rgb(0xFF0000), 63488);
  Scene s;
  s.region({0, 0, 100, 50}, 7);
  s.text({1, 2, 290, 32}, "a\"b\\ 5 °C €\n", Font::NORMAL, 9, Align::CENTER);
  s.block({1, 2, 3, 4}, 5);
  s.line(1, 2, 3, 4, 5);
  EXPECT_EQ(draw_commands(nullptr, s, 1),
            (std::vector<std::string>{"fill 0,0,800,480,1", "fill 0,0,100,50,7",
                                      "xstr 1,2,290,32,1,9,7,1,1,1,\"a\\\"b\\\\ 5 \xB0"
                                      "C ? \"",
                                      "fill 1,2,3,4,5", "line 1,2,3,4,5"}));
}
TEST(Scene, OnlyDifferencesAreSent) {
  auto scene = [](const char *a, const char *b, int bar, int x = 0) {
    Scene s;
    s.region({x, 0, 200, 50}, 7);
    s.text({0, 0, 90, 24}, a, Font::SMALL, 9);
    s.region({x, 50, 200, 50}, 7);
    s.text({0, 50, 90, 24}, b, Font::SMALL, 9);
    s.block({0, 90, bar, 5}, 3);
    return s;
  };
  const Scene old = scene("1", "2", 10);
  EXPECT_TRUE(draw_commands(&old, scene("1", "2", 10), 0).empty());
  EXPECT_EQ(draw_commands(&old, scene("3", "2", 10), 0).size(), 1u);   // one text
  EXPECT_EQ(draw_commands(&old, scene("1", "2", 11), 0).size(), 3u);   // one region
  EXPECT_EQ(draw_commands(&old, scene("1", "2", 10, 5), 0).size(), 6u);  // everything
}
TEST(Scene, TextIsMeasuredCutAndWrapped) {
  EXPECT_GT(text_width("WWW", Font::LARGE), text_width("iii", Font::LARGE));
  EXPECT_EQ(text_width("é", Font::SMALL), text_width("ü", Font::SMALL));
  EXPECT_EQ(cut_text("Gas", Font::SMALL, 100), "Gas");
  const std::string cut = cut_text("Température éééééééé", Font::SMALL, 100);
  EXPECT_TRUE(cut.ends_with("..."));
  EXPECT_LE(text_width(cut, Font::SMALL), 100);
  EXPECT_EQ(cut_text("abc", Font::SMALL, 0), "...");
  EXPECT_EQ(wrap_text("one two\n\nthree", Font::SMALL, 10000), (std::vector<std::string>{"one two", "", "three"}));
  EXPECT_EQ(wrap_text("one two", Font::SMALL, 50), (std::vector<std::string>{"one", "two"}));
}

// ---- The complete display ------------------------------------------------------

struct DisplayTest : testing::Test {
  DisplayTest() {
    for (auto *p : camper.all()) registry.add(p);
    registry.begin();
    panel.state.epoch = 1814104800;  // Sun 27/06/2027 16:00 local time
    panel.state.main_known = panel.state.main_on = true;
    panel.on_set_time = [this](int64_t t) { panel.state.epoch = t; };
  }
  /// Let time pass in steps of 20 ms.
  void run(uint32_t ms) {
    for (uint32_t end = now + ms; now < end; now += 20) step();
  }
  void step() {
    display.tick(now);
    nextion.work();
    while (!nextion.out.empty()) {
      const uint8_t b = nextion.out.front();
      nextion.out.pop_front();
      display.receive(b, now);
    }
  }
  const Scene &scene() { return display.ui().build(now); }
  /// True if the page contains this text, which may be spread over lines.
  bool shows(const std::string &part) {
    std::string all;
    for (const auto &r : scene().regions) {
      for (const auto &i : r.items) all += i.text + " ";
      all += "\n";
    }
    return all.find(part) != std::string::npos;
  }
  /// Middle of the text on the page.
  std::pair<int, int> find(const std::string &text, int skip = 0) {
    for (const auto &r : scene().regions)
      for (const auto &i : r.items)
        if (i.text == text && skip-- == 0) return {i.rect.x + i.rect.w / 2, i.rect.y + i.rect.h / 2};
    ADD_FAILURE() << "not on the page: " << text;
    return {-1, -1};
  }
  void tap_at(int x, int y) {
    nextion.touch(x, y, true);
    run(60);
    nextion.touch(x, y, false);
    run(200);
  }
  void tap(const std::string &text, int skip = 0) {
    const auto [x, y] = find(text, skip);
    tap_at(x, y);
  }
  int sent(const std::string &start) const {
    int n = 0;
    for (const auto &c : nextion.log) n += c.rfind(start, 0) == 0;
    return n;
  }

  uint32_t now = 1000;
  FakeStorage storage;
  FakeCamper camper;
  ProbeRegistry registry{storage};
  Settings settings{storage};
  HistoryStore history;
  bool pump_pin = false;
  PumpOutput pump{[this](bool on) { pump_pin = on; }};
  Panel panel{registry, settings, history, pump};
  FakeNextion nextion;
  PanelDisplay display{panel, [this](const std::string &s) { nextion.write(s); }, 1000};
};

TEST_F(DisplayTest, StartsAndNeverOverflowsTheDisplay) {
  // A slow display: one command per tick.
  for (int i = 0; i < 400; i++, now += 20) {
    display.tick(now);
    nextion.work(1);
    while (!nextion.out.empty()) {
      const uint8_t b = nextion.out.front();
      nextion.out.pop_front();
      display.receive(b, now);
    }
  }
  EXPECT_TRUE(display.link().connected());
  EXPECT_EQ(display.link().errors(), 0u);
  EXPECT_FALSE(nextion.overflowed);
  EXPECT_LE(nextion.most_waiting, NextionLink::MAX_UNANSWERED + 3);
  EXPECT_GT(sent("xstr"), 20);
  EXPECT_EQ(nextion.vars["dim"], 70);
}
TEST_F(DisplayTest, AnUnchangedPageCostsNothing) {
  run(1000);
  nextion.log.clear();
  run(10000);
  EXPECT_EQ(sent("fill") + sent("xstr"), 0);
  EXPECT_GE(sent("get dp"), 4);
}
TEST_F(DisplayTest, DrawsAgainAfterARestartOrOverflow) {
  run(1000);
  nextion.restart();
  nextion.log.clear();
  run(1000);
  EXPECT_EQ(sent("page 0"), 1);
  EXPECT_GT(sent("xstr"), 20);
  nextion.log.clear();
  nextion.answer({0x24});
  run(1000);
  EXPECT_GT(sent("xstr"), 20);
}
TEST_F(DisplayTest, AMissingDisplayStopsThePumpAndIsTriedAgain) {
  settings.set(SettingId::PUMP_FEATURE, 1);
  pump.set_feature(true);
  run(1000);
  tap("Water pump");
  EXPECT_TRUE(pump_pin);
  nextion.powered = false;
  run(4000);
  EXPECT_FALSE(display.link().connected());
  EXPECT_FALSE(pump_pin);
  nextion.restart();
  run(4000);
  EXPECT_TRUE(display.link().connected());
}
TEST_F(DisplayTest, SleepsAndTheWakeTouchPressesNothing) {
  settings.set(SettingId::PUMP_FEATURE, 1);
  pump.set_feature(true);
  run(1000);
  const auto [x, y] = find("Water pump");
  tap_at(x, y);
  EXPECT_TRUE(pump_pin);
  run(61000);
  EXPECT_TRUE(nextion.sleeping);
  EXPECT_FALSE(display.on());
  EXPECT_TRUE(pump_pin);  // a planned sleep does not stop the pump
  nextion.log.clear();
  run(5000);
  EXPECT_TRUE(nextion.log.empty());  // silence, or it would wake up
  tap_at(x, y);
  EXPECT_TRUE(display.on());
  EXPECT_FALSE(nextion.sleeping);
  EXPECT_TRUE(pump_pin);  // not switched off by the touch that woke the screen
  EXPECT_GT(sent("xstr"), 20);
  tap_at(x, y);
  EXPECT_FALSE(pump_pin);
}
TEST_F(DisplayTest, WakesWithoutCoordinatesToo) {
  run(62000);
  ASSERT_TRUE(nextion.sleeping);
  nextion.sleeping = false;
  nextion.answer({0x87});
  run(200);
  EXPECT_TRUE(display.on());
  EXPECT_TRUE(display.link().connected());
}
TEST_F(DisplayTest, AnUpdateIsNeverHidden) {
  run(62000);
  panel.state.update = UpdateState::INSTALLING;
  EXPECT_FALSE(display.on());  // but it does not wake a sleeping screen
  tap_at(400, 300);
  run(100000);
  EXPECT_TRUE(display.on());
}
TEST_F(DisplayTest, DimsAtNight) {
  panel.state.epoch += 7 * 3600;  // 23:00
  run(1000);
  EXPECT_EQ(nextion.vars["dim"], 20);
  settings.set(SettingId::NIGHT_MODE, 0);
  run(1000);
  EXPECT_EQ(nextion.vars["dim"], 70);
}
TEST_F(DisplayTest, NumbersMayContainTheEndMark) {
  NextionLink link([](const std::string &) {});
  std::vector<int32_t> got;
  link.on_number = [&](const std::string &, int32_t v) { got.push_back(v); };
  link.tick(0);
  for (int b : {1, 0xFF, 0xFF, 0xFF, 0x71, 0, 0, 0, 0, 0xFF, 0xFF, 0xFF}) link.receive(b, 0);
  EXPECT_TRUE(link.connected());
  for (int i = 0; i < 3; i++) link.send("get x");
  link.tick(0);
  for (int b : {0x71, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}) link.receive(b, 0);
  for (int b : {1, 0xFF, 0xFF, 0xFF}) link.receive(b, 0);  // perhaps sent, perhaps not
  for (int b : {0x71, 1, 2, 0, 0, 0xFF, 0xFF, 0xFF}) link.receive(b, 0);
  for (int b : {0x1A, 0xFF, 0xFF, 0xFF}) link.receive(b, 0);
  EXPECT_EQ(got, (std::vector<int32_t>{-1, 513}));
  EXPECT_EQ(link.errors(), 1u);
  EXPECT_TRUE(link.idle());
}
TEST_F(DisplayTest, NoiseIsSurvived) {
  run(1000);
  for (int i = 0; i < 300; i++) display.receive(static_cast<uint8_t>(i * 7), now);
  run(6000);
  EXPECT_TRUE(display.link().connected());
}

// ---- Clock of the display --------------------------------------------------------

TEST_F(DisplayTest, TakesTheTimeFromTheDisplayAfterAPowerCut) {
  panel.state.epoch = 0;
  int part = 0;
  for (int v : {2027, 6, 27, 14, 0, 5}) nextion.vars["rtc" + std::to_string(part++)] = v;
  run(200);
  EXPECT_EQ(panel.state.epoch, 1814104805);
}
TEST_F(DisplayTest, AnEmptyClockBatteryGivesNoTime) {
  panel.state.epoch = 0;
  run(1000);
  EXPECT_EQ(panel.state.epoch, 0);
  EXPECT_TRUE(shows("--:--"));
  EXPECT_TRUE(shows("Set the clock"));
  EXPECT_EQ(sent("rtc"), 0);
}
TEST_F(DisplayTest, KeepsTheClockOfTheDisplayRight) {
  run(1000);
  EXPECT_EQ(nextion.vars["rtc0"], 2027);
  EXPECT_EQ(nextion.vars["rtc2"], 27);
  EXPECT_EQ(nextion.vars["rtc3"], 14);  // UTC
  const int writes = sent("rtc0=");
  run(1000);
  EXPECT_EQ(sent("rtc0="), writes);
  panel.state.epoch += 3600;
  run(1000);
  EXPECT_EQ(nextion.vars["rtc3"], 15);
}

// ---- Pages -------------------------------------------------------------------

TEST_F(DisplayTest, EveryPageStaysInItsPlace) {
  camper.battery.set_value(0, 12.85, now);
  for (int m = 0; m < 3000; m++)
    history.sample(history_key(1, 0), Quantity::VOLTAGE, 12 + (m * 37 % 100) * 0.01, panel.state.epoch - (2999 - m) * 60);
  history.set_daily(history_key(2, 1), Quantity::ENERGY, static_cast<int32_t>(panel.state.epoch / 86400), 1.2);
  for (const bool warn : {false, true}) {
    panel.state.alarms = warn ? 15 : 0;  // all warnings at once
    settings.set(SettingId::PUMP_FEATURE, warn);
    pump.set_feature(warn);
    for (int p = 0; p <= static_cast<int>(Page::UPDATES) + 5; p++) {
      if (p <= static_cast<int>(Page::UPDATES)) {
        display.ui().show_probe(1);
        display.ui().show(static_cast<Page>(p));
      } else {
        const auto range = static_cast<Range>(p - static_cast<int>(Page::UPDATES) - 1);
        display.ui().show_graph(range == Range::DAILY_YIELD ? history_key(2, 1) : history_key(1, 0), range);
      }
      const Scene &s = scene();
      const auto inside = [](const Rect &in, const Rect &out) {
        return in.w > 0 && in.h > 0 && in.x >= out.x && in.y >= out.y && in.x + in.w <= out.x + out.w &&
               in.y + in.h <= out.y + out.h;
      };
      for (size_t i = 0; i < s.regions.size(); i++) {
        const Region &r = s.regions[i];
        EXPECT_TRUE(inside(r.rect, {0, 0, SCREEN_W, SCREEN_H})) << "page " << p << " region " << i;
        for (const Item &item : r.items) {
          EXPECT_TRUE(inside(item.rect, r.rect)) << "page " << p << " region " << i << " " << item.text;
          EXPECT_FALSE(item.text.ends_with("...")) << "page " << p << ": " << item.text;
          if (item.kind == Item::Kind::TEXT) {
            EXPECT_GE(item.rect.h, font_height(item.font)) << item.text;
          }
        }
        for (size_t j = 0; j < i; j++) {
          const Rect &a = r.rect, &b = s.regions[j].rect;
          EXPECT_FALSE(a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h)
              << "page " << p << " regions " << j << " and " << i << " overlap";
        }
      }
      for (const Hit &h : s.hits) EXPECT_GE(h.rect.h, 44) << "too small for a finger, page " << p;
    }
  }
}
TEST_F(DisplayTest, HomeShowsValuesAndFaults) {
  camper.battery.set_value(0, 12.85, now);
  camper.waste.set_value(0, 100, now);
  camper.gas.set_fault(0, now);
  EXPECT_TRUE(shows("12.85 V"));
  EXPECT_TRUE(shows("100 %"));
  EXPECT_TRUE(shows("Check wiring"));
  EXPECT_TRUE(shows("No data"));
  now += 200000;
  EXPECT_FALSE(shows("12.85 V"));  // too old
  EXPECT_FALSE(shows("Water pump"));
  registry.set_enabled(1, false);
  EXPECT_FALSE(shows("Voltage"));
}
TEST_F(DisplayTest, ManyTilesGetAMoreButton) {
  std::vector<std::unique_ptr<ValueProbe>> extra;
  for (uint8_t id = 20; id < 30; id++) {
    extra.push_back(std::make_unique<ValueProbe>(ProbeInfo{id, "Extra"}, BATTERY_CHANNELS));
    registry.add(extra.back().get());
    registry.set_enabled(id, true);
  }
  run(500);
  EXPECT_FALSE(shows("12V main"));
  tap("More");
  EXPECT_TRUE(shows("12V main"));
  tap("Energy");
  EXPECT_TRUE(shows("Leisure battery"));
  tap("More");
  tap("More");
  tap("More");
  EXPECT_TRUE(shows("Leisure battery"));
}
TEST_F(DisplayTest, PumpNeedsConfirmationAndCanBeCancelled) {
  run(500);
  tap("Settings");
  tap("Features and warnings");
  tap("Water pump");
  EXPECT_TRUE(shows("really fitted"));
  tap("Cancel");
  EXPECT_EQ(settings.get(SettingId::PUMP_FEATURE), 0);
  tap("Water pump");
  tap("Yes, fitted");
  EXPECT_EQ(settings.get(SettingId::PUMP_FEATURE), 1);
  tap("Water pump");  // off again needs no question
  EXPECT_EQ(settings.get(SettingId::PUMP_FEATURE), 0);
  tap("Send location");
  tap("Home");  // leaving the page is a no
  EXPECT_EQ(settings.get(SettingId::SEND_LOCATION), 0);
}
TEST_F(DisplayTest, MovingOffAButtonCancelsIt) {
  run(500);
  const auto [x, y] = find("Settings");
  nextion.touch(x, y, true);
  run(100);
  nextion.touch(500, 300, false);
  run(100);
  EXPECT_EQ(display.ui().page(), Page::HOME);
}
TEST_F(DisplayTest, HoldingPlusRepeatsButNotForEver) {
  run(500);
  display.ui().show(Page::POWER);
  run(500);
  const auto [x, y] = find("+");  // brightness
  tap_at(x, y);
  EXPECT_EQ(settings.get(SettingId::BRIGHTNESS), 80);
  settings.set(SettingId::BRIGHTNESS, 10);
  nextion.touch(x, y, true);
  run(1000);  // at once, after 500 ms, then every 200 ms
  nextion.touch(x, y, false);
  run(1000);
  EXPECT_EQ(settings.get(SettingId::BRIGHTNESS), 50);
  nextion.touch(x, y, true);
  run(30000);  // the release got lost
  settings.set(SettingId::BRIGHTNESS, 10);
  run(2000);
  EXPECT_EQ(settings.get(SettingId::BRIGHTNESS), 10);
}
TEST_F(DisplayTest, PowerPageAppliesPresetsAndScrolls) {
  run(500);
  display.ui().show(Page::POWER);
  run(500);
  tap("Saver");
  EXPECT_EQ(settings.preset(), Preset::SAVER);
  tap("Custom");
  EXPECT_EQ(settings.preset(), Preset::SAVER);
  while (!shows("Restore defaults")) {
    tap("Down");
    ASSERT_LT(now, 60000u);
  }
  tap("Restore defaults");
  tap("Restore");
  EXPECT_EQ(settings.preset(), Preset::NORMAL);
  tap("Up");
  EXPECT_FALSE(shows("Restore defaults"));
  tap("Back");
  EXPECT_EQ(display.ui().page(), Page::SETTINGS);
}
TEST_F(DisplayTest, ProbePageSwitchesAndCalibrates) {
  camper.battery.set_value(0, 12.85, now);
  run(500);
  tap("Settings");
  tap("Probes");
  tap("Leisure battery");
  tap("+");
  EXPECT_NEAR(registry.offset(0, 0), 0.01, 1e-9);
  EXPECT_TRUE(shows("12.86 V"));
  tap("In use");
  EXPECT_TRUE(shows("no warning for a low battery"));
  tap("Switch off");
  EXPECT_FALSE(registry.enabled(0));
  EXPECT_FALSE(shows("+"));
  tap("In use");  // on again needs no question
  EXPECT_TRUE(registry.enabled(0));
  tap("Voltage");
  EXPECT_EQ(display.ui().page(), Page::GRAPH);
}
TEST_F(DisplayTest, OnlyTheLastBatteryProbeAsksBeforeItIsSwitchedOff) {
  static constexpr Channel LEVEL[] = {{"Level", Quantity::LEVEL, Role::BATTERY_LEVEL, 0, 100}};
  ValueProbe smart({11, "Smart battery"}, LEVEL);
  registry.add(&smart);
  run(500);
  display.ui().show_probe(1);
  tap("In use");
  EXPECT_FALSE(registry.enabled(0));  // the other one can still warn
  display.ui().show_probe(11);
  tap("In use");
  EXPECT_TRUE(shows("no warning for a low battery"));
}
TEST_F(DisplayTest, GraphShowsTheTouchedMoment) {
  run(500);
  tap("Graphs");
  EXPECT_TRUE(shows("Nothing recorded yet"));
  for (int m = 0; m < 60; m++)
    history.sample(history_key(1, 0), Quantity::VOLTAGE, 12.5, panel.state.epoch - (59 - m) * 60);
  tap("Hour");
  EXPECT_TRUE(shows("Lowest 12.50"));
  tap_at(785, 250);
  EXPECT_TRUE(shows("16:00:   12.50 V"));
  tap("Day");
  tap_at(210, 250);
  EXPECT_TRUE(shows("no data"));
  tap(">");
  EXPECT_TRUE(shows("Solar: Power"));
  tap("<");
  tap("<");
  EXPECT_TRUE(shows("Temperature: Outside"));
  registry.set_enabled(6, false);  // its graph is open: back to the battery
  EXPECT_TRUE(shows("Leisure battery: Voltage"));
  panel.state.epoch = 0;
  EXPECT_TRUE(shows("Set the clock first"));
}
TEST_F(DisplayTest, GpsPageAppearsWithItsProbe) {
  run(500);
  camper.gps.set_value(0, 50.85034, now);
  tap("GPS");
  EXPECT_TRUE(shows("50.85034°"));
  int refreshed = 0;
  panel.on_refresh = [&] { refreshed++; };
  tap("Look for satellites now");
  EXPECT_EQ(refreshed, 1);
  EXPECT_TRUE(shows("Looking for satellites"));
  run(3500);
  EXPECT_FALSE(shows("Looking for satellites"));
  registry.set_enabled(3, false);
  EXPECT_TRUE(shows("GPS is switched off."));
  display.ui().show(Page::HOME);
  EXPECT_FALSE(shows("GPS"));
}
TEST_F(DisplayTest, ClockCanBeSetByHand) {
  run(500);
  display.ui().show(Page::CLOCK);
  run(500);
  EXPECT_TRUE(shows("16"));
  tap("+", 1);  // hour; the first + belongs to the time zone
  tap("-", 2);  // minute: from 0 to 59
  tap("Down");
  tap("Set the clock");
  EXPECT_EQ(panel.state.epoch, 1814104800 + 3600 + 59 * 60);
  // 31 February does not exist.
  panel.state.epoch = epoch_from_local({2027, 1, 31, 12, 0, 0, 0}, 1);
  display.ui().show(Page::CLOCK);
  run(100);
  const int64_t before = panel.state.epoch;
  tap("Down");
  for (int i = 0; i < 12 && !shows("2"); i++) tap("+");
  const auto [x, y] = find("1");
  tap_at(735, y);
  (void) x;
  tap("Set the clock");
  EXPECT_TRUE(shows("This date does not exist"));
  EXPECT_EQ(panel.state.epoch, before);
}
TEST_F(DisplayTest, UpdatesAreAskedForAndConfirmed) {
  std::vector<std::string> log;
  panel.on_check_update = [&] { log.push_back("check"); };
  panel.on_install_update = [&] { log.push_back("install"); };
  panel.on_dev_upload = [&] { log.push_back("upload"); };
  panel.state.firmware = "1.0.0";
  run(500);
  display.ui().show(Page::UPDATES);
  run(500);
  tap("Look for updates");
  tap("Install the update");
  EXPECT_TRUE(shows("No update found"));
  panel.state.update = UpdateState::AVAILABLE;
  panel.state.new_firmware = "1.1.0";
  EXPECT_TRUE(shows("Version 1.1.0 can be installed"));
  tap("Install the update");
  tap("Install");
  tap("Development upload");
  tap("Restart");
  panel.state.dev_upload = true;
  tap("Close the development upload");
  EXPECT_EQ(log, (std::vector<std::string>{"check", "install", "upload", "upload"}));
  run(4000);  // until the short messages are gone
  for (auto s : {UpdateState::INSTALLING, UpdateState::FAILED, UpdateState::REFUSED}) {
    panel.state.update = s;
    EXPECT_FALSE(shows("No update found"));
  }
}

// ---- Panel ---------------------------------------------------------------------

TEST_F(DisplayTest, ChangesAreCheckedAndReported) {
  int changes = 0;
  panel.on_settings_changed = [&] { changes++; };
  EXPECT_TRUE(panel.set_setting(SettingId::SCREEN_OFF_S, 120));
  EXPECT_FALSE(panel.set_setting(SettingId::SCREEN_OFF_S, 1));
  EXPECT_FALSE(panel.set_probe(30, true));
  EXPECT_FALSE(panel.set_offset(5, 0, 1));  // a level cannot be corrected
  EXPECT_EQ(changes, 1);
  EXPECT_FALSE(panel.set_time(5));
  panel.on_set_time = nullptr;
  EXPECT_FALSE(panel.set_time(1814104800));
}

// ---- Wi-Fi -------------------------------------------------------------------

struct WifiPageTest : DisplayTest {
  WifiPageTest() {
    panel.wifi.on_search = [] { return true; };
    panel.wifi.on_connect = [this](const WifiLogin &l) { login = l; };
    panel.wifi.on_save = [](const WifiLogin &) {};
    run(500);
    tap("Settings");
    tap("Wi-Fi");
    panel.wifi.tick(now, "");
    panel.wifi.found({{"router", -50, true}, {"camping", -70, false}});
    run(1100);
  }
  WifiLogin login;
};

TEST_F(WifiPageTest, AsksForNetworkAndPassword) {
  EXPECT_TRUE(shows("Wi-Fi not set up"));
  tap("router");
  EXPECT_TRUE(shows("Password of router"));
  tap("Connect");
  EXPECT_EQ(login.name, "");  // no password yet
  EXPECT_TRUE(shows("at least 8"));
  tap("Shift");
  for (const char *key : {"A", "b", "x", "Del", "Space", "123", "1", "#+=", "~", "abc", "c", "d", "e"}) tap(key);
  EXPECT_TRUE(shows("Ab 1~cde|"));
  tap("Connect");
  EXPECT_EQ(login.name, "router");
  EXPECT_EQ(login.password, "Ab 1~cde");
  EXPECT_TRUE(shows("Connecting to router"));
  panel.wifi.tick(now, "");
  panel.wifi.tick(now, "router");
  panel.state.wifi = true;
  EXPECT_TRUE(shows("Connected to router"));
}
TEST_F(WifiPageTest, OpenAndHiddenNetworks) {
  tap("camping");
  EXPECT_TRUE(shows("It has no password"));
  tap("Connect");
  EXPECT_EQ(login.name, "camping");
  panel.wifi.tick(now + WifiSetup::CONNECT_MS, "");
  EXPECT_TRUE(shows("Could not connect to camping"));
  while (!shows("hidden name")) tap("Down");
  tap("Network with a hidden name");
  tap("Next");
  EXPECT_TRUE(shows("Name of the network"));
  tap("h");
  tap("Next");
  EXPECT_TRUE(shows("Password of h"));
  for (int i = 0; i < 8; i++) tap("p");
  tap("Connect");
  EXPECT_EQ(login.name, "h");
  EXPECT_EQ(login.password, "pppppppp");
}
TEST_F(WifiPageTest, KeyboardHasEveryCharacterAndForgetsThePassword) {
  tap("router");
  std::string missing;
  auto on_page = [this](char c) {
    for (const auto &r : scene().regions)
      for (const auto &i : r.items)
        if (i.text == std::string(1, c)) return true;
    return false;
  };
  std::string left;
  for (char c = '!'; c <= '~'; c++) left += c;
  for (const char *next : {"Shift", "123", "#+=", "abc"}) {
    std::erase_if(left, on_page);
    tap(next);
  }
  EXPECT_EQ(left, "");
  tap("a");
  EXPECT_TRUE(shows("a|"));
  tap("Back");  // searches again
  panel.wifi.tick(now, "");
  panel.wifi.found({{"router", -50, true}});
  tap("router");
  EXPECT_TRUE(shows("Password of router"));
  EXPECT_FALSE(shows("a|"));
}
