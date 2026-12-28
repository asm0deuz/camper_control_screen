// Tests of read_plan.h: when each probe is read.
#include <gtest/gtest.h>

#include "fakes.h"
#include "read_plan.h"

using namespace camper;

struct ReadPlanTest : testing::Test {
  static constexpr uint32_t MINUTE = 60000;
  ReadPlanTest() {
    int *counts[] = {&wired_reads, &tank_reads, &gps_reads, &gas_reads, &solar_reads};
    ValueProbe *probes[] = {&wired, &tank, &gps, &gas, &solar};
    for (size_t i = 0; i < 5; i++) {
      probes[i]->on_request = [count = counts[i]] { ++*count; };
      probes[i]->start();
    }
    plan.add(&wired, Schedule::FAST);
    plan.add(&tank, Schedule::TANK);
    plan.add(&gps, Schedule::GPS);
    plan.add(&gas, Schedule::GAS);
    plan.add(&solar, Schedule::BLUETOOTH);
    plan.apply(settings);
  }
  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now != end; now += 1000) scans += plan.tick(now, display, settings);
  }
  FakeStorage storage;
  Settings settings{storage};
  ReadPlan plan;
  ValueProbe wired{{1, "Wired"}, BATTERY_CHANNELS}, tank{{2, "Tank"}, BATTERY_CHANNELS}, gps{{3, "GPS"}, BATTERY_CHANNELS};
  ValueProbe gas{{4, "Gas", Transport::BLUETOOTH}, BATTERY_CHANNELS};
  ValueProbe solar{{5, "Solar", Transport::BLUETOOTH}, BATTERY_CHANNELS};
  uint32_t now = 0u - 90 * MINUTE;  // the millisecond counter wraps during the tests
  bool display = false;
  int scans = 0, wired_reads = 0, tank_reads = 0, gps_reads = 0, gas_reads = 0, solar_reads = 0;
};

TEST_F(ReadPlanTest, GasAloneIsReadOnceAnHour) {
  solar.stop();
  run(180 * MINUTE);
  EXPECT_EQ(scans, 3);
  EXPECT_EQ(gas_reads, 3);
  settings.set(SettingId::GAS_INTERVAL_MIN, 15);
  run(60 * MINUTE);
  EXPECT_EQ(scans, 7);
}
TEST_F(ReadPlanTest, SwitchingTheDisplayOnReadsAtOnce) {
  solar.stop();
  run(10 * MINUTE);
  EXPECT_EQ(scans, 1);
  EXPECT_EQ(tank_reads, 1);
  display = true;
  run(4000);
  EXPECT_EQ(scans, 2);
  EXPECT_EQ(gas_reads, 2);
  EXPECT_EQ(tank_reads, 2);
  EXPECT_TRUE(gas.live());
  run(30 * MINUTE);  // not again while it stays on
  EXPECT_EQ(scans, 2);
  display = false;
  run(1000);
  EXPECT_FALSE(gas.live());
  display = true;
  run(4000);
  EXPECT_EQ(scans, 3);
}
TEST_F(ReadPlanTest, TheShortestIntervalDecidesAndOneScanServesAll) {
  run(60 * MINUTE);
  EXPECT_EQ(scans, 60);
  EXPECT_EQ(gas_reads, 60);
  settings.set(SettingId::BLE_INTERVAL_MIN, 15);
  settings.set(SettingId::GAS_INTERVAL_MIN, 5);
  scans = 0;
  run(60 * MINUTE);
  EXPECT_EQ(scans, 12);
}
TEST_F(ReadPlanTest, NoScanWithoutBluetoothProbes) {
  gas.stop();
  solar.stop();
  display = true;
  run(120 * MINUTE);
  EXPECT_EQ(scans, 0);
}
TEST_F(ReadPlanTest, WiredProbesFollowTheirOwnSettings) {
  run(60 * MINUTE);
  EXPECT_NEAR(wired_reads, 360, 2);
  EXPECT_EQ(tank_reads, 4);
  EXPECT_EQ(gps_reads, 0);  // has its own timing
  settings.set(SettingId::WIRED_INTERVAL_S, 60);
  wired_reads = 0;
  run(60 * MINUTE);
  EXPECT_NEAR(wired_reads, 60, 1);
  plan.restart();
  run(4000);
  EXPECT_EQ(tank_reads, 9);
}
TEST_F(ReadPlanTest, AnHourlyValueStaysValidUntilTheNextOnes) {
  gas.set_value(0, 12, now);
  EXPECT_EQ(gas.read(0, now + 130 * MINUTE).status, Status::OK);
  EXPECT_EQ(gas.read(0, now + 152 * MINUTE).status, Status::STALE);
  settings.set(SettingId::GAS_INTERVAL_MIN, 15);
  plan.apply(settings);
  EXPECT_EQ(gas.read(0, now + 60 * MINUTE).status, Status::STALE);
}
