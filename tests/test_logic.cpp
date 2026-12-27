// Tests of sensors, time, power, pump, GPS and alarms.
#include <gtest/gtest.h>

#include "alarms.h"
#include "fakes.h"
#include "gps_logic.h"
#include "local_time.h"
#include "output_module.h"
#include "power.h"
#include "sensors.h"

using namespace camper;

// ---- Tank rods --------------------------------------------------------------

TEST(Tank, EveryRodCombination) {
  EXPECT_EQ(tank_level({false, false, false}), 0);
  EXPECT_EQ(tank_level({true, false, false}), 33);
  EXPECT_EQ(tank_level({true, true, false}), 67);
  EXPECT_EQ(tank_level({true, true, true}), 100);
  // Water cannot reach a high rod without touching the lower ones.
  EXPECT_FALSE(tank_level({false, true, false}));
  EXPECT_FALSE(tank_level({false, false, true}));
  EXPECT_FALSE(tank_level({false, true, true}));
  EXPECT_FALSE(tank_level({true, false, true}));
}
TEST(Tank, RodIsWetOnlyIfBothDirectionsConduct) {
  EXPECT_TRUE(rod_is_wet({2.5f, 0.8f}));
  EXPECT_FALSE(rod_is_wet({0.0f, 3.3f}));  // dry
  EXPECT_FALSE(rod_is_wet({3.3f, 3.3f}));  // wire shorted to plus
  EXPECT_FALSE(rod_is_wet({0.0f, 0.0f}));  // wire shorted to minus
}

// ---- Temperature, voltage, current -------------------------------------------

TEST(Resistance, OpenAndShortedSensorsAreFaults) {
  EXPECT_NEAR(*sensor_resistance(1.65f, 3.3f, 10000), 10000, 1);
  EXPECT_FALSE(sensor_resistance(3.29f, 3.3f, 10000));  // open
  EXPECT_FALSE(sensor_resistance(0.01f, 3.3f, 10000));  // short
  EXPECT_FALSE(sensor_resistance(NAN, 3.3f, 10000));
  EXPECT_FALSE(sensor_resistance(1, 0, 10000));
}
TEST(Temperature, CurveMatchesAnNtcBetweenThePoints) {
  auto ntc = [](double t) { return 10000 * std::exp(3950 * (1 / (t + 273.15) - 1 / 298.15)); };
  TemperatureCurve curve({{{0, (float) ntc(0)}, {20, (float) ntc(20)}, {40, (float) ntc(40)}}});
  ASSERT_TRUE(curve.valid());
  for (double t : {-20.0, -5.0, 0.0, 13.0, 25.0, 40.0, 50.0}) EXPECT_NEAR(curve.celsius(ntc(t)), t, 0.3) << t;
}
TEST(Temperature, CurveWorksForSensorsThatRise) {
  // KTY81-110: 815 ohm at 0, 1000 at 25, 1122 at 40 degrees; 1040 is its value at 30.
  TemperatureCurve curve({{{0, 815}, {25, 1000}, {40, 1122}}});
  EXPECT_NEAR(curve.celsius(1040), 30, 0.5);
}
TEST(Temperature, BadCalibrationIsRefused) {
  EXPECT_FALSE(TemperatureCurve({{{0, 1000}, {20, 1000}, {40, 500}}}).valid());
  EXPECT_FALSE(TemperatureCurve({{{0, 0}, {20, 1000}, {40, 500}}}).valid());
  EXPECT_TRUE(std::isnan(TemperatureCurve({{{0, 0}, {20, 1}, {40, 2}}}).celsius(100)));
  EXPECT_TRUE(std::isnan(TemperatureCurve({{{0, 300}, {20, 200}, {40, 100}}}).celsius(0)));
}
TEST(Electrical, DividerAndShuntSign) {
  EXPECT_NEAR(divider_input(1.0f, 100000, 10000), 11.0f, 0.001);
  // Consumers draw current: the battery side of the shunt is higher, result negative.
  EXPECT_NEAR(shunt_current(10, 1), -10, 0.001);
  EXPECT_NEAR(shunt_current(-5, 1), 5, 0.001);  // charging
  EXPECT_TRUE(std::isnan(shunt_current(5, 0)));
}

// ---- Time -------------------------------------------------------------------

constexpr int64_t utc(int y, int mo, int d, int h, int mi) { return days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60; }

TEST(Time, KnownDates) {
  EXPECT_EQ(utc(1970, 1, 1, 0, 0), 0);
  const DateTime t = civil_from_epoch(utc(2028, 2, 29, 13, 5) + 7);
  EXPECT_EQ(t.year, 2028);
  EXPECT_EQ(t.month, 2);
  EXPECT_EQ(t.day, 29);
  EXPECT_EQ(t.hour, 13);
  EXPECT_EQ(t.minute, 5);
  EXPECT_EQ(t.second, 7);
  EXPECT_EQ(t.weekday, 2);  // a Tuesday
  EXPECT_EQ(civil_from_epoch(-1).year, 1969);
}
TEST(Time, SummerTimeChangesAtTheRightMoment) {
  // Central Europe 2027: 28 March and 31 October, both at 01:00 UTC.
  EXPECT_EQ(local_time(utc(2027, 3, 28, 0, 59), 1).hour, 1);
  EXPECT_EQ(local_time(utc(2027, 3, 28, 1, 0), 1).hour, 3);
  EXPECT_EQ(local_time(utc(2027, 10, 31, 0, 59), 1).hour, 2);
  EXPECT_EQ(local_time(utc(2027, 10, 31, 1, 0), 1).hour, 2);
  EXPECT_EQ(utc_offset(utc(2027, 7, 1, 0, 0), 0), 3600);
  EXPECT_EQ(utc_offset(utc(2027, 7, 1, 0, 0), 3), 3 * 3600);  // Turkey: no change
  EXPECT_EQ(utc_offset(utc(2027, 7, 1, 0, 0), 99), 0);
}
TEST(Time, LocalInputConvertsBackAllYear) {
  for (int zone = 0; zone < TIME_ZONE_COUNT; zone++) {
    for (int64_t t = utc(2027, 1, 1, 0, 30); t < utc(2028, 1, 1, 0, 0); t += 3600) {
      const DateTime local = local_time(t, zone);
      const int64_t back = epoch_from_local(local, zone);
      // The hour that exists twice in autumn may give either of its two meanings.
      EXPECT_TRUE(back == t || local_time(back, zone).hour == local.hour) << t;
    }
  }
}
TEST(Time, ALostClockIsNotValid) {
  EXPECT_FALSE(time_valid(0));
  EXPECT_FALSE(time_valid(946684800));  // 2000-01-01, where the clock chip starts
  EXPECT_TRUE(time_valid(utc(2026, 12, 27, 0, 0)));
}

// ---- Power ------------------------------------------------------------------

TEST(ScreenPower, TurnsOffThenSleeps) {
  ScreenPower p(0);
  PowerConfig c;
  EXPECT_EQ(p.tick(59999, c, true, false), PowerState::ACTIVE);
  EXPECT_EQ(p.tick(60000, c, true, false), PowerState::STANDBY);
  EXPECT_EQ(p.tick(659999, c, true, false), PowerState::STANDBY);
  EXPECT_EQ(p.tick(660000, c, true, false), PowerState::DEEP_SLEEP);
}
TEST(ScreenPower, WakeTouchNeverPressesAButton) {
  ScreenPower p(0);
  p.tick(60000, {}, true, false);
  EXPECT_FALSE(p.touch(61000));
  EXPECT_EQ(p.state(), PowerState::ACTIVE);
  EXPECT_FALSE(p.touch(61050));  // same finger, still down
  p.release();
  EXPECT_TRUE(p.touch(61500));
}
TEST(ScreenPower, NeverSleepsIfItCannotWakeOrIsToldNotTo) {
  PowerConfig cannot;
  cannot.can_wake = false;
  PowerConfig never;
  never.deep_sleep_ms = 0;
  for (const auto &c : {cannot, never}) {
    ScreenPower p(0);
    p.tick(60000, c, true, false);
    EXPECT_EQ(p.tick(100000000, c, true, false), PowerState::STANDBY);
  }
}
TEST(ScreenPower, SleepsSoonWhenTheMainIsOff) {
  PowerConfig c;
  c.deep_sleep_ms = 0;
  ScreenPower p(0);
  EXPECT_EQ(p.tick(20000, c, false, false), PowerState::STANDBY);
  EXPECT_EQ(p.tick(30000, c, false, false), PowerState::DEEP_SLEEP);
  c.sleep_on_main_off = false;
  ScreenPower q(0);
  EXPECT_EQ(q.tick(30000, c, false, false), PowerState::ACTIVE);
}
TEST(ScreenPower, AnUpdateKeepsItAwake) {
  ScreenPower p(0);
  EXPECT_EQ(p.tick(9000000, {}, true, true), PowerState::ACTIVE);
  EXPECT_EQ(p.tick(9000001, {}, true, false), PowerState::ACTIVE);
}
TEST(Night, MayPassMidnight) {
  EXPECT_TRUE(is_night(23 * 60, 22 * 60, 7 * 60));
  EXPECT_TRUE(is_night(6 * 60, 22 * 60, 7 * 60));
  EXPECT_FALSE(is_night(7 * 60, 22 * 60, 7 * 60));
  EXPECT_TRUE(is_night(13 * 60, 12 * 60, 14 * 60));
  EXPECT_FALSE(is_night(13 * 60, 600, 600));
}
TEST(LowBattery, IgnoresShortDipsAndNeedsARealRecovery) {
  LowBatteryGuard g;
  EXPECT_FALSE(g.update(11.5f, 12, true, 0));
  EXPECT_FALSE(g.update(12.5f, 12, true, 30000));  // the pump stopped
  EXPECT_FALSE(g.update(11.5f, 12, true, 40000));
  EXPECT_TRUE(g.update(11.5f, 12, true, 100000));
  EXPECT_TRUE(g.update(12.2f, 12, true, 900000));  // not enough
  EXPECT_TRUE(g.update(12.4f, 12, true, 1000000));
  EXPECT_TRUE(g.update(12.4f, 12, true, 1599999));
  EXPECT_FALSE(g.update(12.4f, 12, true, 1600000));
}
TEST(LowBattery, FeatureOffEndsItAtOnce) {
  LowBatteryGuard g;
  g.update(11, 12, true, 0);
  g.update(11, 12, true, 60000);
  EXPECT_TRUE(g.active());
  EXPECT_FALSE(g.update(11, 12, false, 60001));
}

// ---- Pump -------------------------------------------------------------------

struct PumpTest : testing::Test {
  int pin = -1;
  PumpOutput pump{[this](bool on) { pin = on; }};
};
TEST_F(PumpTest, OffAtBootAndRefusesWhileTheFeatureIsOff) {
  EXPECT_EQ(pin, 0);
  EXPECT_FALSE(pump.command(true, 0));
  EXPECT_FALSE(pump.is_on());
  EXPECT_EQ(pin, 0);
  EXPECT_STREQ(pump.name(), "Water pump");
}
TEST_F(PumpTest, StopsAtTheTimeLimit) {
  pump.set_feature(true);
  EXPECT_FALSE(pump.is_on());  // enabling the feature does not start the pump
  pump.set_time_limit(60000);
  EXPECT_TRUE(pump.command(true, 1000));
  EXPECT_EQ(pump.remaining_s(1000), 60u);
  pump.command(true, 50000);  // pressing again does not extend the limit
  pump.tick(60999);
  EXPECT_EQ(pin, 1);
  pump.tick(61000);
  EXPECT_EQ(pin, 0);
  EXPECT_EQ(pump.remaining_s(61000), 0u);
}
TEST_F(PumpTest, StopsWhenTheFeatureIsSwitchedOff) {
  pump.set_feature(true);
  pump.command(true, 0);
  pump.set_feature(false);
  EXPECT_EQ(pin, 0);
  EXPECT_FALSE(pump.feature());
}
TEST_F(PumpTest, LostLinkStopsItButPlannedSleepDoesNot) {
  pump.set_feature(true);
  pump.command(true, 0);
  pump.link_lost(true);
  EXPECT_EQ(pin, 1);
  pump.link_lost(false);
  EXPECT_EQ(pin, 0);
}

// ---- GPS --------------------------------------------------------------------

TEST(Gps, DistanceAndScaling) {
  EXPECT_NEAR(distance_m(50.85, 4.35, 50.86, 4.35), 1112, 2);
  EXPECT_NEAR(distance_m(0, 179.999, 0, -179.999), 222, 1);
  EXPECT_NEAR(distance_m(0, -179.999, 0, 179.999), 222, 1);
  EXPECT_EQ(degrees_to_e7(-4.3517103), -43517103);
  EXPECT_DOUBLE_EQ(e7_to_degrees(508503396), 50.8503396);
}
TEST(Gps, ReceiverRunsOnlyWhenNeeded) {
  GpsScheduler g;
  const uint32_t parked = 1800000, moving = 120000;
  EXPECT_TRUE(g.tick(0, parked, moving));  // first fix right after the start
  g.on_fix(50.85, 4.35, 0, 20000);
  EXPECT_FALSE(g.tick(20000, parked, moving));
  EXPECT_FALSE(g.tick(1799999, parked, moving));
  EXPECT_TRUE(g.tick(1800000, parked, moving));
  // No sky view: give up after the timeout and wait for the next turn.
  EXPECT_TRUE(g.tick(1889999, parked, moving));
  EXPECT_FALSE(g.tick(1890000, parked, moving));
}
TEST(Gps, DetectsMovement) {
  GpsScheduler by_speed, by_distance, by_engine;
  by_speed.on_fix(50, 4, 50, 0);
  EXPECT_TRUE(by_speed.moving());
  by_distance.on_fix(50, 4, 0, 0);
  EXPECT_FALSE(by_distance.moving());
  by_distance.on_fix(50.0005, 4, 0, 1000);  // 55 m: drift
  EXPECT_FALSE(by_distance.moving());
  by_distance.on_fix(50.01, 4, 0, 2000);
  EXPECT_TRUE(by_distance.moving());
  by_engine.starter_voltage(12.8f, 0);
  EXPECT_FALSE(by_engine.moving());
  by_engine.starter_voltage(14.1f, 0);
  EXPECT_TRUE(by_engine.moving());
  by_engine.tick(GpsScheduler::STOPPED_MS, 1, 1);
  EXPECT_FALSE(by_engine.moving());
  by_speed.reset();
  EXPECT_FALSE(by_speed.moving());
}

TEST(Gps, RefreshStartsAMeasurementAtOnce) {
  GpsScheduler gps;
  EXPECT_TRUE(gps.tick(0, 1800000, 120000));
  gps.on_fix(50, 4, 0, 1000);
  EXPECT_FALSE(gps.tick(2000, 1800000, 120000));
  gps.refresh();
  EXPECT_TRUE(gps.tick(3000, 1800000, 120000));
}

TEST(Gps, SleepMessageHasAValidChecksum) {
  const auto m = ubx_sleep_message();
  uint8_t a = 0, b = 0;
  for (size_t i = 2; i < 22; i++) b = static_cast<uint8_t>(b + (a = static_cast<uint8_t>(a + m[i])));
  EXPECT_EQ(m[4] + m[5] * 256u + 8, m.size());
  EXPECT_EQ(m[22], a);
  EXPECT_EQ(m[23], b);
}

// ---- Alarms -----------------------------------------------------------------

struct AlarmTest : testing::Test {
  AlarmTest() {
    for (auto *p : camper.all()) registry.add(p);
    registry.begin();
  }
  uint16_t update(bool low = false) { return monitor.update(registry, settings, low, 0); }
  FakeStorage storage;
  FakeCamper camper;
  ProbeRegistry registry{storage};
  Settings settings{storage};
  AlarmMonitor monitor;
};
TEST_F(AlarmTest, NothingWithoutData) { EXPECT_EQ(update(), 0); }
TEST_F(AlarmTest, EachAlarmHasItsOwnBit) {
  camper.waste.set_value(0, 1, 0);
  EXPECT_EQ(update(), alarm_bit(Alarm::WASTE_FULL));
  camper.gas.set_value(0, 10, 0);
  camper.outside.set_value(0, -3, 0);
  EXPECT_EQ(update(true), 0b1111);
  EXPECT_EQ(monitor.mask(), 0b1111);
}
TEST_F(AlarmTest, DoesNotFlickerAroundTheLimit) {
  camper.gas.set_value(0, 19, 0);
  EXPECT_NE(update(), 0);
  camper.gas.set_value(0, 21, 0);
  EXPECT_NE(update(), 0);
  camper.gas.set_value(0, 24, 0);
  EXPECT_EQ(update(), 0);
  camper.outside.set_value(0, 1.9, 0);
  EXPECT_NE(update(), 0);
  camper.outside.set_value(0, 3, 0);
  EXPECT_NE(update(), 0);
  camper.outside.set_value(0, 4, 0);
  EXPECT_EQ(update(), 0);
}
TEST_F(AlarmTest, ALostSensorIsNoAllClear) {
  camper.waste.set_value(0, 1, 0);
  update();
  camper.waste.set_fault(0, 0);
  EXPECT_EQ(update(), alarm_bit(Alarm::WASTE_FULL));
}
TEST_F(AlarmTest, DisabledProbesAndFeaturesRaiseNothing) {
  camper.waste.set_value(0, 1, 0);
  camper.outside.set_value(0, -5, 0);
  update(true);
  registry.set_enabled(4, false);
  registry.set_enabled(1, false);
  settings.set(SettingId::FROST_WARNING, 0);
  EXPECT_EQ(update(true), 0);
}
TEST(Alarms, HaveNames) {
  for (int a = 0; a < static_cast<int>(Alarm::COUNT); a++) EXPECT_STRNE(alarm_name(static_cast<Alarm>(a)), "");
  EXPECT_STREQ(alarm_name(Alarm::COUNT), "");
}
