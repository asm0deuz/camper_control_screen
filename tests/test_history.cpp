// Tests of the graph data and of saving it to flash.
#include <gtest/gtest.h>

#include "fakes.h"
#include "history.h"
#include "local_time.h"

using namespace camper;

namespace {
// Start exactly at the beginning of a 4 hour slot to keep the numbers simple.
constexpr int64_t T0 = 1798200000 / 14400 * 14400;
constexpr HistoryKey KEY = history_key(1, 0);

int filled(const std::vector<Point> &points) {
  int n = 0;
  for (const auto &p : points) n += p.avg != GAP;
  return n;
}
}  // namespace

TEST(History, AveragesAndKeepsLowsAndHighs) {
  HistoryStore h;
  for (int m = 0; m < 10; m++) h.sample(KEY, Quantity::VOLTAGE, m == 4 ? 11.0 : 12.5, T0 + m * 60);
  h.sample(KEY, Quantity::VOLTAGE, 13, T0 + 600);
  const auto day = h.read(KEY, Range::DAY, T0 + 600);
  ASSERT_EQ(day.size(), 144u);
  EXPECT_EQ(day[142], (Point{1235, 1100, 1250}));
  EXPECT_EQ(day[143], (Point{1300, 1300, 1300}));  // the point still being filled
  EXPECT_EQ(day[141], Point{});
}
TEST(History, AllFourRangesFillAndRollOver) {
  HistoryStore h;
  const int days = 40;  // longer than the longest range
  for (int m = 0; m < days * 1440; m++) h.sample(KEY, Quantity::VOLTAGE, 10 + m / 1440 * 0.1, T0 + m * 60);
  const int64_t now = T0 + (days * 1440 - 1) * 60;
  for (uint8_t r = 0; r < 4; r++) {
    const auto points = h.read(KEY, static_cast<Range>(r), now);
    ASSERT_EQ(points.size(), RANGES[r].points);
    EXPECT_EQ(filled(points), RANGES[r].points) << RANGES[r].name;
    EXPECT_EQ(points.back().avg, 1390) << RANGES[r].name;
  }
  EXPECT_EQ(h.read(KEY, Range::MONTH, now).front().avg, 1090);  // 31 days earlier
}
TEST(History, MissingTimeIsAGapNotAZero) {
  HistoryStore h;
  h.sample(KEY, Quantity::VOLTAGE, 12, T0);
  h.sample(KEY, Quantity::VOLTAGE, NAN, T0 + 60);
  h.sample(KEY, Quantity::VOLTAGE, 12, T0 + 300);
  const auto hour = h.read(KEY, Range::HOUR, T0 + 420);
  EXPECT_EQ(filled(hour), 2);
  EXPECT_EQ(hour[52].avg, 1200);  // 7 minutes ago
  EXPECT_EQ(hour[53].avg, GAP);
  EXPECT_EQ(hour[57].avg, 1200);
  EXPECT_EQ(hour[59].avg, GAP);
}
TEST(History, OldPointsDoNotReturnAfterALongPause) {
  HistoryStore h;
  for (int m = 0; m < 60; m++) h.sample(KEY, Quantity::VOLTAGE, 12, T0 + m * 60);
  h.sample(KEY, Quantity::VOLTAGE, 13, T0 + 86400);
  h.sample(KEY, Quantity::VOLTAGE, 13, T0 + 86460);
  EXPECT_EQ(filled(h.read(KEY, Range::HOUR, T0 + 86460)), 2);
}
TEST(History, SettingTheClockBackDropsWronglyDatedPoints) {
  HistoryStore h;
  for (int m = 0; m < 120; m++) h.sample(KEY, Quantity::VOLTAGE, 12, T0 + 1000000 + m * 60);
  for (int m = 0; m < 5; m++) h.sample(KEY, Quantity::VOLTAGE, 13, T0 + m * 60);
  const auto hour = h.read(KEY, Range::HOUR, T0 + 240);
  EXPECT_EQ(filled(hour), 5);
  EXPECT_EQ(hour.back().avg, 1300);
}
TEST(History, UnknownChannelIsAllGaps) {
  HistoryStore h;
  EXPECT_EQ(filled(h.read(77, Range::WEEK, T0)), 0);
  EXPECT_EQ(h.memory_bytes(), 0u);
}
TEST(History, ScalingFitsTheExpectedRanges) {
  EXPECT_EQ(to_steps(230.4, history_scale(Quantity::VOLTAGE)), 23040);
  EXPECT_EQ(to_steps(-12.3, history_scale(Quantity::TEMPERATURE)), -123);
  EXPECT_EQ(to_steps(1e9, 1), 32767);
  EXPECT_EQ(to_steps(-1e9, 1), -32767);  // never the value that means "gap"
  EXPECT_EQ(to_steps(NAN, 1), GAP);
}
TEST(History, MemoryStaysWithinThePlan) {
  HistoryStore h;
  for (int k = 0; k < 40; k++) {
    for (int64_t t : {0, 14400, 28800}) h.sample(static_cast<HistoryKey>(8 + k), Quantity::VOLTAGE, 12, T0 + t);
  }
  EXPECT_LT(h.memory_bytes(), 150000u);
}

// ---- Production per day -----------------------------------------------------

TEST(DailyYield, YesterdaysTotalIsNotCountedAfterMidnight) {
  DailyYield y;
  EXPECT_DOUBLE_EQ(y.update(100, 0.5), 0.5);
  EXPECT_DOUBLE_EQ(y.update(100, 1.2), 1.2);
  EXPECT_DOUBLE_EQ(y.update(101, 1.2), 0);  // 00:01, the counter still shows yesterday
  EXPECT_DOUBLE_EQ(y.update(101, 1.2), 0);
  EXPECT_DOUBLE_EQ(y.update(101, 0.0), 0);  // sunrise
  EXPECT_DOUBLE_EQ(y.update(101, 0.3), 0.3);
  EXPECT_DOUBLE_EQ(y.update(102, 0.3), 0);
  EXPECT_DOUBLE_EQ(y.update(102, 0.9), 0.9);  // reset missed, but clearly a new day
}
TEST(DailyYield, IsStoredOncePerChange) {
  HistoryStore h;
  int saved = 0;
  h.on_point = [&](const HistoryRecord &) { saved++; };
  h.set_daily(KEY, Quantity::ENERGY, 20000, 0.5);
  h.set_daily(KEY, Quantity::ENERGY, 20000, 0.5);
  h.set_daily(KEY, Quantity::ENERGY, 20000, 0.8);
  h.set_daily(KEY, Quantity::ENERGY, 20002, 0.1);
  EXPECT_EQ(saved, 3);
  const auto p = h.read(KEY, Range::DAILY_YIELD, 20002LL * 86400);
  ASSERT_EQ(p.size(), 31u);
  EXPECT_EQ(p[30].avg, 10);
  EXPECT_EQ(p[29].avg, GAP);
  EXPECT_EQ(p[28].avg, 80);
}

// ---- Flash ------------------------------------------------------------------

struct FlashTest : testing::Test {
  static HistoryRecord record(uint32_t n) {
    return {KEY, Range::DAY, 1000 + n, {static_cast<int16_t>(n % 30000), 1, 2}};
  }
  std::vector<HistoryRecord> load(FlashLog &log) {
    std::vector<HistoryRecord> out;
    log.begin([&](const HistoryRecord &r) { out.push_back(r); });
    return out;
  }
};
TEST_F(FlashTest, Crc) { EXPECT_EQ(crc16(reinterpret_cast<const uint8_t *>("123456789"), 9), 0x29B1); }
TEST_F(FlashTest, SurvivesRestartsAndContinues) {
  FakeFlash flash(4);
  uint32_t n = 0;
  for (int boot = 0; boot < 6; boot++) {
    FlashLog log(flash);
    EXPECT_EQ(load(log).size(), n);
    for (int i = 0; i < 50; i++) log.add(record(n++));
    EXPECT_TRUE(log.flush());
    EXPECT_EQ(log.pending(), 0u);
  }
  FlashLog log(flash);
  const auto all = load(log);
  ASSERT_EQ(all.size(), 300u);
  for (uint32_t i = 0; i < 300; i++) EXPECT_EQ(all[i], record(i));
}
TEST_F(FlashTest, ReusesTheOldestSectorAndWearsEvenly) {
  FakeFlash flash(4);
  FlashLog log(flash);
  load(log);
  for (uint32_t i = 0; i < 255 * 40; i++) {
    log.add(record(i));
    if (i % 100 == 0) log.flush();
  }
  log.flush();
  for (int e : flash.erases) EXPECT_EQ(e, 10);
  FlashLog again(flash);
  const auto all = load(again);
  EXPECT_EQ(all.size(), 255u * 4);
  EXPECT_EQ(all.back(), record(255 * 40 - 1));
}
TEST_F(FlashTest, PowerCutAtAnyByteLosesOnlyUnfinishedRecords) {
  // 300 records cross a sector border, so the cut also hits erase and header.
  for (int64_t cut = 0; cut < 300 * 16 + 32; cut += 7) {
    FakeFlash flash(3);
    flash.bytes_until_failure = cut;
    FlashLog log(flash);
    load(log);
    for (int i = 0; i < 300; i++) log.add(record(i));
    log.flush();
    flash.bytes_until_failure = -1;
    FlashLog after(flash);
    const auto saved = load(after);
    for (size_t i = 0; i < saved.size(); i++) ASSERT_EQ(saved[i], record(i)) << "cut at " << cut;
    EXPECT_GE(static_cast<int64_t>(saved.size()), cut / 16 - 2);
    // Writing goes on normally after the cut.
    after.add(record(5000));
    EXPECT_TRUE(after.flush());
    FlashLog last(flash);
    EXPECT_EQ(load(last).back(), record(5000)) << "cut at " << cut;
  }
}
TEST_F(FlashTest, FailedWriteIsTriedAgain) {
  FakeFlash flash(3);
  FlashLog log(flash);
  load(log);
  flash.bytes_until_failure = 0;
  log.add(record(1));
  EXPECT_FALSE(log.flush());
  EXPECT_EQ(log.pending(), 1u);
  flash.bytes_until_failure = -1;
  EXPECT_TRUE(log.flush());
}
TEST_F(FlashTest, TooSmallAreaIsRefused) {
  FakeFlash flash(1);
  FlashLog log(flash);
  EXPECT_FALSE(log.begin([](const HistoryRecord &) {}));
  log.add(record(1));
  EXPECT_FALSE(log.flush());
}
TEST_F(FlashTest, GraphsComeBackAfterAPowerCut) {
  FakeFlash flash(16);
  const int64_t end = T0 + 3 * 86400;
  {
    HistoryStore h;
    FlashLog log(flash);
    load(log);
    h.on_point = [&](const HistoryRecord &r) { log.add(r); };
    for (int64_t t = T0; t <= end; t += 60) h.sample(KEY, Quantity::VOLTAGE, 12.5, t);
    log.flush();
  }
  HistoryStore h;
  FlashLog log(flash);
  log.begin([&](const HistoryRecord &r) { h.restore(r); });
  EXPECT_EQ(filled(h.read(KEY, Range::DAY, end)), 143);  // all but the unfinished point
  EXPECT_EQ(filled(h.read(KEY, Range::WEEK, end)), 72);
  EXPECT_EQ(filled(h.read(KEY, Range::MONTH, end)), 18);
  h.restore({KEY, static_cast<Range>(9), 5, {}});  // damaged range: ignored
}
