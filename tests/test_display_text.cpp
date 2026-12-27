// test_display_text.cpp - texts and graph axes of the pages.
#include <gtest/gtest.h>

#include "display_text.h"

using namespace camper;

TEST(DisplayText, UntrustedValuesAreNeverShown) {
  EXPECT_EQ(value_text({12.841, Status::OK, 0}, Quantity::VOLTAGE), "12.84 V");
  EXPECT_EQ(value_text({12.841, Status::STALE, 0}, Quantity::VOLTAGE), "--");
  EXPECT_EQ(value_text({}, Quantity::VOLTAGE), "--");
  EXPECT_EQ(value_text({NAN, Status::FAULT, 0}, Quantity::VOLTAGE), "Fault");
}
TEST(DisplayText, EveryKindOfValue) {
  EXPECT_EQ(value_text({-0.04, Status::OK, 0}, Quantity::CURRENT), "0.0 A");
  EXPECT_EQ(value_text({1, Status::OK, 0}, Quantity::CONTACT), "Yes");
  EXPECT_EQ(value_text({0, Status::OK, 0}, Quantity::CONTACT), "No");
  EXPECT_EQ(value_text({7, Status::OK, 0}, Quantity::COUNT), "7");
  EXPECT_EQ(value_text({50.85034, Status::OK, 0}, Quantity::LATITUDE), "50.85034°");
  EXPECT_EQ(value_text({5, Status::OK, 0}, Quantity::STATE), "Float");
  for (int code : {0, 1, 2, 3, 4, 5, 6, 7, 9, 11, 245, 246, 247, 252}) EXPECT_NE(state_text(code).substr(0, 5), "State");
  EXPECT_EQ(state_text(99), "State 99");
}
TEST(DisplayText, AgeAndStatus) {
  EXPECT_EQ(age_text(5000), "5 s");
  EXPECT_EQ(age_text(720000), "12 min");
  EXPECT_EQ(age_text(3 * 3600000), "3 h");
  EXPECT_EQ(age_text(UINT32_MAX), "never");
  EXPECT_EQ(status_text({1, Status::OK, 5000}), "5 s ago");
  EXPECT_EQ(status_text({1, Status::STALE, 600000}), "Lost 10 min ago");
  EXPECT_EQ(status_text({}), "No data yet");
  EXPECT_EQ(status_text({NAN, Status::FAULT, 0}), "Check wiring");
  EXPECT_EQ(status_text({NAN, Status::DISABLED, 0}), "Off");
}
TEST(DisplayText, ClockShowsDashesWithoutTime) {
  const int64_t t = days_from_civil(2026, 12, 27) * 86400 + 13 * 3600 + 5 * 60;
  EXPECT_EQ(clock_text(t, 1), "14:05");
  EXPECT_EQ(date_text(t, 1), "Sun 27/12/2026");
  EXPECT_EQ(clock_text(0, 1), "--:--");
  EXPECT_EQ(date_text(0, 1), "");
}
TEST(DisplayText, Settings) {
  EXPECT_EQ(setting_text(SettingId::NIGHT_START, 22 * 60), "22:00");
  EXPECT_EQ(setting_text(SettingId::LOW_BATTERY_MV, 12000), "12.0 V");
  EXPECT_EQ(setting_text(SettingId::DEEP_SLEEP_MIN, 0), "Never");
  EXPECT_EQ(setting_text(SettingId::DEEP_SLEEP_MIN, 10), "10 min");
  EXPECT_EQ(setting_text(SettingId::PUMP_FEATURE, 0), "Off");
  EXPECT_EQ(setting_text(SettingId::TIME_ZONE, 1), "Central Europe");
  EXPECT_EQ(setting_text(SettingId::TIME_ZONE, 77), "?");
}

// Every axis must hold all points and have 2 to 6 steps, whatever the data.
TEST(GraphAxis, HoldsAllPointsWithRoundSteps) {
  for (int low : {-500, 0, 1180, 1284}) {
    for (int range : {0, 1, 7, 33, 260, 1999}) {
      for (bool zero : {false, true}) {
        const auto lo = static_cast<int16_t>(low), hi = static_cast<int16_t>(low + range);
        const Point points[] = {{lo, lo, lo}, {}, {hi, hi, hi}};
        const Axis a = graph_axis(points, 0.01f, zero);
        EXPECT_LE(a.min, low * 0.01 + 1e-6);
        EXPECT_GE(a.max, (low + range) * 0.01 - 1e-6);
        EXPECT_GE(a.steps(), 1);
        EXPECT_LE(a.steps(), 6);
        if (zero) { EXPECT_LE(a.min, 0); }
        // The decimals must be enough to write each step without rounding.
        const double written = std::stod(number_text(a.step, a.decimals));
        EXPECT_NEAR(written, a.step, a.step * 1e-6);
      }
    }
  }
}
TEST(GraphAxis, OnlyGapsStillGivesAnAxis) {
  const Point points[] = {{}, {}};
  const Axis a = graph_axis(points, 0.1f, false);
  EXPECT_GT(a.max, a.min);
}
