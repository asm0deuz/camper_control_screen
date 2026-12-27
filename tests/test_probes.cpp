// Tests of the probe interface, the registry and the settings.
#include <gtest/gtest.h>

#include "fakes.h"
#include "probe_registry.h"
#include "settings.h"

using namespace camper;

// ---- Contract: every probe type must pass these tests. ----------------------
// Add a new probe class to PROBE_FACTORIES at the bottom of this section.

struct ProbeFactory {
  const char *name;
  std::unique_ptr<Probe> (*make)();
  void (*feed)(Probe &, uint32_t now_ms);  // deliver a valid value on channel 0
};
class ProbeContract : public testing::TestWithParam<ProbeFactory> {};

TEST_P(ProbeContract, DescribesItselfWithinTheLimitsOfTheScreen) {
  auto p = GetParam().make();
  EXPECT_GE(p->info().id, 1);
  EXPECT_LE(p->info().id, 31);
  EXPECT_LE(strlen(p->info().name), 19u);
  EXPECT_GT(p->channels().size(), 0u);
  EXPECT_LE(p->channels().size(), MAX_CHANNELS);
  for (const auto &c : p->channels()) {
    EXPECT_LE(strlen(c.name), 15u);
    EXPECT_NE(c.quantity, Quantity::NONE);
    EXPECT_LT(c.min, c.max);
  }
}
TEST_P(ProbeContract, HasNoDataBeforeTheFirstValue) {
  auto p = GetParam().make();
  p->start();
  EXPECT_EQ(p->read(0, 0).status, Status::NO_DATA);
}
TEST_P(ProbeContract, GivesOkThenStale) {
  auto p = GetParam().make();
  p->set_stale_ms(1000);
  p->start();
  GetParam().feed(*p, 5000);
  EXPECT_EQ(p->read(0, 5500).status, Status::OK);
  EXPECT_EQ(p->read(0, 5500).age_ms, 500u);
  EXPECT_EQ(p->read(0, 6001).status, Status::STALE);
}
TEST_P(ProbeContract, ForgetsValuesWhenStoppedAndIgnoresNewOnes) {
  auto p = GetParam().make();
  p->start();
  GetParam().feed(*p, 100);
  p->stop();
  EXPECT_EQ(p->read(0, 100).status, Status::NO_DATA);
  GetParam().feed(*p, 200);
  EXPECT_EQ(p->read(0, 200).status, Status::NO_DATA);
}
TEST_P(ProbeContract, UnknownChannelIsNoData) {
  auto p = GetParam().make();
  p->start();
  EXPECT_EQ(p->read(MAX_CHANNELS, 0).status, Status::NO_DATA);
  EXPECT_EQ(p->read(255, 0).status, Status::NO_DATA);
}
TEST_P(ProbeContract, SurvivesTheWrapOfTheMillisecondCounter) {
  auto p = GetParam().make();
  p->set_stale_ms(1000);
  p->start();
  GetParam().feed(*p, UINT32_MAX - 100);
  EXPECT_EQ(p->read(0, 200).status, Status::OK);
}

const ProbeFactory PROBE_FACTORIES[] = {
    {"ValueProbe", [] { return std::unique_ptr<Probe>(new ValueProbe({1, "Battery"}, BATTERY_CHANNELS)); },
     [](Probe &p, uint32_t now) { static_cast<ValueProbe &>(p).set_value(0, 12.5, now); }},
};
INSTANTIATE_TEST_SUITE_P(AllProbeTypes, ProbeContract, testing::ValuesIn(PROBE_FACTORIES),
                         [](const auto &info) { return std::string(info.param.name); });

// ---- ValueProbe -------------------------------------------------------------

TEST(ValueProbe, ImpossibleValuesAreFaultsNotNumbers) {
  ValueProbe p({1, "Battery"}, BATTERY_CHANNELS);
  p.start();
  for (double bad : {-0.1, 20.1, static_cast<double>(NAN)}) {
    p.set_value(0, bad, 10);
    EXPECT_EQ(p.read(0, 10).status, Status::FAULT);
    EXPECT_TRUE(std::isnan(p.read(0, 10).value));
  }
  p.set_value(0, 12, 20);
  EXPECT_EQ(p.read(0, 20).status, Status::OK);
  p.set_fault(0, 30);
  EXPECT_EQ(p.read(0, 30).status, Status::FAULT);
}
TEST(ValueProbe, SwitchesPowerAndOnlyMeasuresWhileRunning) {
  ValueProbe p({1, "Battery"}, BATTERY_CHANNELS);
  int powered = -1, requests = 0;
  p.on_power = [&](bool on) { powered = on; };
  p.on_request = [&] { requests++; };
  p.request();
  EXPECT_EQ(requests, 0);
  p.start();
  p.request();
  EXPECT_EQ(powered, 1);
  EXPECT_EQ(requests, 1);
  p.stop();
  EXPECT_EQ(powered, 0);
}
TEST(Quantity, UnitsAndDecimals) {
  EXPECT_STREQ(unit_of(Quantity::VOLTAGE), "V");
  EXPECT_STREQ(unit_of(Quantity::CONTACT), "");
  for (int q = 1; q <= 13; q++) EXPECT_NE(unit_of(static_cast<Quantity>(q)), nullptr);
  EXPECT_EQ(decimals_of(Quantity::LATITUDE), 5);
  EXPECT_EQ(decimals_of(Quantity::POWER), 0);
  EXPECT_EQ(decimals_of(Quantity::CURRENT), 1);
}

// ---- Registry ---------------------------------------------------------------

TEST(Registry, RefusesBadAndDuplicateIds) {
  FakeStorage storage;
  ProbeRegistry r(storage);
  ValueProbe a({1, "A"}, BATTERY_CHANNELS), same({1, "B"}, BATTERY_CHANNELS), zero({0, "C"}, BATTERY_CHANNELS),
      high({32, "D"}, BATTERY_CHANNELS);
  EXPECT_TRUE(r.add(&a));
  EXPECT_FALSE(r.add(&same));
  EXPECT_FALSE(r.add(&zero));
  EXPECT_FALSE(r.add(&high));
  EXPECT_EQ(r.size(), 1u);
}
TEST(Registry, DisablingHidesValueAndSurvivesRestart) {
  FakeStorage storage;
  {
    FakeCamper c;
    ProbeRegistry r(storage);
    r.add(&c.battery);
    r.begin();
    c.battery.set_value(0, 12.5, 0);
    const auto revision = r.revision();
    EXPECT_TRUE(r.set_enabled(1, false));
    EXPECT_NE(r.revision(), revision);
    EXPECT_EQ(r.read(0, 0, 0).status, Status::DISABLED);
    EXPECT_FALSE(r.has_role(Role::LEISURE_VOLTAGE));
    EXPECT_EQ(r.read_role(Role::LEISURE_VOLTAGE, 0).status, Status::NO_DATA);
    EXPECT_FALSE(r.set_enabled(9, true));
  }
  FakeCamper c;
  ProbeRegistry r(storage);
  r.add(&c.battery);
  r.begin();
  EXPECT_FALSE(r.enabled(0));
  EXPECT_FALSE(c.battery.running());
  EXPECT_TRUE(r.set_enabled(1, true));
  EXPECT_TRUE(c.battery.running());
}
TEST(Registry, UnchangedSwitchDoesNotWearFlash) {
  FakeStorage storage;
  FakeCamper c;
  ProbeRegistry r(storage);
  r.add(&c.battery);
  r.begin();
  r.set_enabled(1, true);
  EXPECT_EQ(storage.writes, 0);
}
TEST(Registry, OffsetIsAppliedCheckedAndSaved) {
  FakeStorage storage;
  FakeCamper c;
  ProbeRegistry r(storage);
  for (auto *p : c.all()) r.add(p);
  r.begin();
  c.battery.set_value(0, 12.5, 0);
  EXPECT_TRUE(r.set_offset(1, 0, 0.123));
  EXPECT_NEAR(r.read(0, 0, 0).value, 12.623, 1e-6);
  EXPECT_FALSE(r.set_offset(1, 1, 1));    // no such channel
  EXPECT_FALSE(r.set_offset(9, 0, 1));    // no such probe
  EXPECT_FALSE(r.set_offset(3, 0, 1));    // a position cannot be calibrated
  EXPECT_FALSE(r.set_offset(1, 0, NAN));
  FakeCamper again;
  ProbeRegistry r2(storage);
  r2.add(&again.battery);
  r2.begin();
  EXPECT_NEAR(r2.offset(0, 0), 0.123, 1e-6);
}
TEST(Registry, KnowsWhetherBluetoothIsNeeded) {
  FakeStorage storage;
  FakeCamper c;
  ProbeRegistry r(storage);
  int asked = 0;
  c.solar.on_request = [&] { asked++; };
  for (auto *p : c.all()) r.add(p);
  r.begin();
  EXPECT_TRUE(r.any_enabled(Transport::BLUETOOTH));
  r.request_all(Transport::WIRED);
  EXPECT_EQ(asked, 0);
  r.request_all(Transport::BLUETOOTH);
  EXPECT_EQ(asked, 1);
  r.set_enabled(2, false);
  r.set_enabled(5, false);
  EXPECT_FALSE(r.any_enabled(Transport::BLUETOOTH));
}

// ---- Settings ---------------------------------------------------------------

TEST(Settings, EveryDefaultAndSaverValueIsAllowed) {
  for (size_t i = 0; i < SETTING_COUNT; i++) {
    const auto id = static_cast<SettingId>(i);
    EXPECT_TRUE(setting_valid(id, setting_info(id).default_value)) << i;
    if (setting_info(id).rule != SaverRule::KEEP) {
      EXPECT_TRUE(setting_valid(id, setting_info(id).saver_value)) << i;
    }
  }
}
TEST(Settings, PlanDefaults) {
  FakeStorage storage;
  Settings s(storage);
  EXPECT_EQ(s.get(SettingId::SCREEN_OFF_S), 60);
  EXPECT_EQ(s.get(SettingId::DEEP_SLEEP_MIN), 10);
  EXPECT_EQ(s.get(SettingId::PUMP_FEATURE), 0);
  EXPECT_EQ(s.get(SettingId::SEND_LOCATION), 0);
  EXPECT_EQ(s.get(SettingId::AUTO_UPDATE), 0);
  EXPECT_EQ(s.get(SettingId::LOW_BATTERY_MV), 12000);
}
TEST(Settings, RefusesValuesOutsideTheLimits) {
  FakeStorage storage;
  Settings s(storage);
  EXPECT_FALSE(s.set(SettingId::SCREEN_OFF_S, 0));  // "never" must not exist
  EXPECT_FALSE(s.set(SettingId::SCREEN_OFF_S, 601));
  EXPECT_FALSE(s.set(SettingId::BLE_INTERVAL_MIN, 3));
  EXPECT_FALSE(setting_valid(SettingId::COUNT, 0));
  EXPECT_EQ(storage.writes, 0);
}
TEST(Settings, SurviveARestartAndIgnoreDamagedValues) {
  FakeStorage storage;
  Settings(storage).set(SettingId::SCREEN_OFF_S, 120);
  storage.data[KEY_SETTING + static_cast<int>(SettingId::BRIGHTNESS)] = 9999;
  Settings s(storage);
  s.begin();
  EXPECT_EQ(s.get(SettingId::SCREEN_OFF_S), 120);
  EXPECT_EQ(s.get(SettingId::BRIGHTNESS), 70);
}
TEST(Settings, PresetsAreRecognisedAndKeepPersonalChoices) {
  FakeStorage storage;
  Settings s(storage);
  EXPECT_EQ(s.preset(), Preset::NORMAL);
  s.set(SettingId::LOW_BATTERY_MV, 12800);  // for example a lithium battery
  s.apply_preset(Preset::SAVER);
  EXPECT_EQ(s.preset(), Preset::SAVER);
  EXPECT_EQ(s.get(SettingId::LOW_BATTERY_MV), 12800);
  s.set(SettingId::BRIGHTNESS, 50);
  EXPECT_EQ(s.preset(), Preset::CUSTOM);
  s.apply_preset(Preset::CUSTOM);
  EXPECT_EQ(s.get(SettingId::BRIGHTNESS), 50);
  s.restore_defaults(SettingPage::POWER);
  EXPECT_EQ(s.get(SettingId::LOW_BATTERY_MV), 12000);
  EXPECT_EQ(s.preset(), Preset::NORMAL);
}
TEST(Settings, LowBatterySavesWithoutForgettingTheUsersChoice) {
  FakeStorage storage;
  Settings s(storage);
  s.set(SettingId::DEEP_SLEEP_MIN, 0);  // never
  s.set(SettingId::TANK_INTERVAL_MIN, 20);
  s.set(SettingId::SCREEN_OFF_S, 15);   // already better than Saver
  s.set_low_battery(true);
  EXPECT_EQ(s.effective(SettingId::DEEP_SLEEP_MIN), 2);
  EXPECT_EQ(s.effective(SettingId::TANK_INTERVAL_MIN), 60);
  EXPECT_EQ(s.effective(SettingId::SCREEN_OFF_S), 15);
  EXPECT_EQ(s.effective(SettingId::TIME_ZONE), 1);
  EXPECT_EQ(s.get(SettingId::TANK_INTERVAL_MIN), 20);
  s.set_low_battery(false);
  EXPECT_EQ(s.effective(SettingId::DEEP_SLEEP_MIN), 0);
}
TEST(Settings, StepsStayWithinLimitsAndChoices) {
  EXPECT_EQ(setting_step(SettingId::SCREEN_OFF_S, 60, 1), 75);
  EXPECT_EQ(setting_step(SettingId::SCREEN_OFF_S, 15, -1), 15);
  EXPECT_EQ(setting_step(SettingId::BLE_INTERVAL_MIN, 2, 1), 5);
  EXPECT_EQ(setting_step(SettingId::BLE_INTERVAL_MIN, 15, 1), 15);
  EXPECT_EQ(setting_step(SettingId::BLE_INTERVAL_MIN, 5, -1), 2);
  EXPECT_EQ(setting_step(SettingId::BLE_INTERVAL_MIN, 1, -1), 1);
  EXPECT_EQ(setting_step(SettingId::BLE_INTERVAL_MIN, 4, 1), 1);
}
