// Tests of the PowerUrus / RoyPow battery messages.
//
// The two recordings come from the tests of aiobmsble (Apache-2.0): a 105 Ah battery at
// 13.48 V, 96 %, charging with 0.35 A.
#include <gtest/gtest.h>

#include "display_text.h"
#include "probe.h"
#include "roypow_link.h"

using namespace camper;
using Bytes = std::vector<uint8_t>;

namespace {
const Bytes PAGE3 = {0xEA, 0xD1, 0x01, 0x1A, 0xFF, 0x03, 0x32, 0x00, 0x23, 0x00, 0x00, 0x00, 0x00, 0x04, 0x3B,
                     0x3B, 0x3B, 0x3C, 0x00, 0x10, 0x00, 0x00, 0x00, 0x0C, 0x07, 0x00, 0x00, 0x00, 0xEF, 0xF5};
const Bytes PAGE4 = {0xEA, 0xD1, 0x01, 0x39, 0xFF, 0x04, 0x01, 0x60, 0x02, 0x00, 0x02, 0x03, 0x00, 0x01, 0x04, 0x9A,
                     0x28, 0x05, 0x00, 0x01, 0x06, 0x9E, 0x24, 0x07, 0x00, 0x01, 0x08, 0x7F, 0x7D, 0x09, 0xFF, 0xFF,
                     0x0A, 0x04, 0xD4, 0x0B, 0x00, 0x16, 0x4A, 0x70, 0x0C, 0x25, 0x03, 0x17, 0x00, 0x51, 0x45, 0x05,
                     0x44, 0x0D, 0x2E, 0x0D, 0x29, 0x0D, 0x14, 0x4E, 0x00, 0x00, 0x00, 0x6F, 0xF5};
const Bytes MODULE = {'A', 'T', '+', 'S', 'T', 'A', 'T', '\r', '\n'};

/// Send in packets of 20 bytes, like Bluetooth does.
void send(RoypowReader &r, const Bytes &m) {
  for (size_t i = 0; i < m.size(); i += 20) r.receive(std::span(m).subspan(i, std::min<size_t>(20, m.size() - i)));
}
/// Change one byte and make the check byte right again.
Bytes changed(Bytes m, size_t at, uint8_t value) {
  m[m.size() - 2] ^= m[at] ^ value;
  m[at] = value;
  return m;
}
}  // namespace

TEST(Roypow, Questions) {
  EXPECT_EQ(RoypowReader::question(3), (Bytes{0xEA, 0xD1, 0x01, 0x04, 0xFF, 0x03, 0xF8, 0xF5}));
  EXPECT_EQ(RoypowReader::question(4), (Bytes{0xEA, 0xD1, 0x01, 0x04, 0xFF, 0x04, 0xFF, 0xF5}));
}
TEST(Roypow, RecordedAnswers) {
  RoypowReader r;
  Bytes first = MODULE, last = PAGE4;
  first.insert(first.end(), PAGE3.begin(), PAGE3.end());  // the module text may come first
  last.insert(last.end(), MODULE.begin(), MODULE.end());  // or last
  send(r, MODULE);
  send(r, first);
  EXPECT_TRUE(r.has(3));
  EXPECT_FALSE(r.complete());
  send(r, last);
  ASSERT_TRUE(r.complete());
  const RoypowValues &v = r.values();
  EXPECT_NEAR(v.current, 0.35, 1e-9);
  EXPECT_NEAR(v.voltage, 13.48, 1e-9);
  EXPECT_NEAR(v.power(), 4.718, 1e-9);
  EXPECT_EQ(v.level, 96);
  EXPECT_NEAR(v.remaining_ah, 98.173, 1e-9);
  EXPECT_FALSE(v.has_hours_left);
  EXPECT_TRUE(v.has_temperature);
  EXPECT_EQ(v.temperature, 20);
  EXPECT_EQ(v.state(), BatteryState::CHARGING);
  r.reset();
  EXPECT_FALSE(r.has(3));
}
TEST(Roypow, Consumption) {
  RoypowReader r;
  send(r, changed(changed(PAGE3, 6, 0x33), 7, 0x10));  // 0x1023 = 41.31 A out
  send(r, changed(changed(PAGE4, 30, 0), 31, 90));
  ASSERT_TRUE(r.complete());
  EXPECT_NEAR(r.values().current, -41.31, 1e-9);
  EXPECT_LT(r.values().power(), -500);
  EXPECT_TRUE(r.values().has_hours_left);
  EXPECT_NEAR(r.values().hours_left, 1.5, 1e-9);
  EXPECT_EQ(r.values().state(), BatteryState::IN_USE);
}
TEST(Roypow, States) {
  auto state = [](const Bytes &m) {
    RoypowReader r;
    send(r, m);
    EXPECT_TRUE(r.has(3));
    return state_text(static_cast<int>(r.values().state()));
  };
  EXPECT_EQ(state(PAGE3), "Charging");
  EXPECT_EQ(state(changed(PAGE3, 6, 0x33)), "In use");
  EXPECT_EQ(state(changed(PAGE3, 8, 0)), "Resting");
  EXPECT_EQ(state(changed(PAGE3, 24, 5)), "Output off");
  EXPECT_EQ(state(changed(PAGE3, 11, 1)), "Warning");
}
TEST(Roypow, NoTemperatureSensors) {
  for (const uint8_t count : {0, 200}) {
    RoypowReader r;
    send(r, changed(PAGE3, 13, count));
    EXPECT_TRUE(r.has(3));
    EXPECT_FALSE(r.values().has_temperature);
  }
}
TEST(Roypow, DamagedMessagesAreIgnoredAndTheNextOneWorks) {
  Bytes check = PAGE3, tail = PAGE3, head = PAGE3;
  check[8] ^= 1;
  tail.back() = 0;
  head[0] = 0;
  const Bytes other_page = changed(PAGE3, 5, 9);
  const Bytes too_short = {0xEA, 0xD1, 0x01, 0x04, 0xFF, 0x04, 0xFF, 0xF5};  // right, but empty
  for (const Bytes &bad : {check, tail, head, other_page, too_short, RoypowReader::question(3), Bytes{0xEA, 0xD1, 0x01},
                           Bytes{0xEA, 0xD1, 0x01, 0x00}, Bytes{}}) {
    RoypowReader r;
    send(r, bad);
    EXPECT_FALSE(r.has(3) || r.has(4));
    send(r, PAGE3);
    EXPECT_TRUE(r.has(3));
  }
}
TEST(ValueProbe, AValueCanBeWithdrawn) {
  static constexpr Channel CHANNELS[] = {{"Time", Quantity::DURATION, Role::NONE, 0, 1100}};
  ValueProbe p({1, "Battery"}, CHANNELS);
  p.start();
  p.set_value(0, 5, 0);
  EXPECT_EQ(value_text(p.read(0, 0), Quantity::DURATION), "5.0 h");
  p.clear_value(0);
  p.clear_value(200);
  EXPECT_EQ(p.read(0, 0).status, Status::NO_DATA);
}

// ---- Connecting -----------------------------------------------------------------

/// The link with a simulated radio and battery.
struct RoypowLinkTest : testing::Test {
  RoypowLinkTest() {
    link.on_connect = [this] {
      connects++;
      radio.scanning = true;
      radio.idle = false;
      connect_ms = now;
    };
    link.on_disconnect = [this] { radio = {}; };
    link.on_send = [this](const Bytes &m) {
      questions++;
      if (!answers) return;
      send_to_link(m[5] == 3 ? PAGE3 : PAGE4);
    };
    link.on_values = [this](const RoypowValues &) { readings++; };
    link.on_problem = [this](const char *reason) { problems.push_back(reason); };
  }
  void send_to_link(const Bytes &m) {
    for (size_t i = 0; i < m.size(); i += 20)
      link.receive(std::span(m).subspan(i, std::min<size_t>(20, m.size() - i)));
  }
  void run(uint32_t ms) {
    for (const uint32_t end = now + ms; now < end; now += 20) {
      // A second after the scan starts, the battery is found; or the scan ends.
      if (radio.scanning && connect_ms != 0 && now - connect_ms >= (present ? 1000u : 10000u)) {
        radio.scanning = false;
        radio.connected = present;
        radio.idle = !present;
        connect_ms = 0;
        if (present) link.ready(now);
      }
      link.tick(now, live, radio);
    }
  }
  RoypowLink link;
  RoypowLink::Radio radio;
  uint32_t now = 1000, connect_ms = 0;
  bool live = false, present = true, answers = true;
  int connects = 0, questions = 0, readings = 0;
  std::vector<std::string> problems;
};

TEST_F(RoypowLinkTest, OneShortConnectionPerReading) {
  run(60000);
  EXPECT_EQ(connects, 0);  // does nothing by itself
  link.request(now);
  run(3000);
  EXPECT_EQ(readings, 1);
  EXPECT_TRUE(radio.idle);
  run(60000);
  EXPECT_EQ(connects, 1);
  EXPECT_TRUE(problems.empty());
}
TEST_F(RoypowLinkTest, WaitsForTheNormalScan) {
  radio.scanning = true;
  link.request(now);
  run(10000);
  EXPECT_EQ(connects, 0);
  radio.scanning = false;
  run(3000);
  EXPECT_EQ(readings, 1);
  radio.scanning = true;  // for ever
  link.request(now);
  run(26000);
  EXPECT_EQ(problems, (std::vector<std::string>{"Bluetooth stays busy"}));
}
TEST_F(RoypowLinkTest, LiveReadsOverAndOverInOneConnection) {
  live = true;
  run(30000);
  EXPECT_EQ(connects, 1);
  EXPECT_GE(readings, 10);
  link.request(now);  // the reading of every minute changes nothing
  radio.scanning = true;  // and neither does the scan for the other devices
  run(6000);
  EXPECT_EQ(connects, 1);
  EXPECT_GE(readings, 12);
  radio.scanning = false;
  live = false;
  run(3000);
  EXPECT_TRUE(radio.idle);  // the phone app can connect again
  const int before = readings;
  run(60000);
  EXPECT_EQ(readings, before);
}
TEST_F(RoypowLinkTest, LiveReconnectsButNotAllTheTime) {
  live = true;
  run(10000);
  radio = {};  // out of reach
  present = false;
  run(120000);
  EXPECT_EQ(problems, (std::vector<std::string>{"connection lost"}));  // said once
  EXPECT_GE(connects, 3);
  EXPECT_LE(connects, 5);
  present = true;
  const int before = readings;
  run(45000);
  EXPECT_GT(readings, before);
  // Switching the display on again tries at once.
  live = false;
  run(1000);
  live = true;
  const int connected = connects;
  run(100);
  EXPECT_EQ(connects, connected + 1);
}
TEST_F(RoypowLinkTest, GivesUpOnABatteryThatDoesNotAnswer) {
  answers = false;
  link.request(now);
  run(20000);
  EXPECT_EQ(questions, 3);
  EXPECT_EQ(readings, 0);
  EXPECT_EQ(problems.size(), 1u);
  EXPECT_TRUE(radio.idle);
}
TEST_F(RoypowLinkTest, ALostConnectionEndsTheReading) {
  answers = false;
  link.request(now);
  run(2000);
  radio.connected = false;
  run(100);
  EXPECT_EQ(problems, (std::vector<std::string>{"connection lost"}));
}
TEST_F(RoypowLinkTest, StopsWhenSwitchedOffOrRefused) {
  live = true;
  run(5000);
  link.stop(now);
  EXPECT_TRUE(radio.idle);
  live = false;
  run(100);
  link.request(now);
  run(500);
  link.refuse("this is another type of battery", now);
  EXPECT_TRUE(radio.idle);
  EXPECT_EQ(problems.size(), 1u);
}
