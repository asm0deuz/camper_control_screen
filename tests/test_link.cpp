// Tests of the link between the boards and of the messages to Home Assistant.
#include <gtest/gtest.h>

#include "fakes.h"
#include "io_server.h"
#include "local_time.h"
#include "mqtt_messages.h"
#include "screen_model.h"

using namespace camper;
using namespace camper::protocol;

/// Both boards, connected by a perfect or a broken cable.
struct LinkTest : testing::Test {
  LinkTest() {
    for (auto *p : camper.all()) registry.add(p);
    registry.begin();
    server.state.epoch = 1798300000;
    server.state.firmware = "1.0.0";
  }
  /// Let the screen send requests until it has nothing left to ask.
  void exchange(int limit = 200) {
    while (limit-- > 0) {
      auto request = model.next(now);
      if (!request) return;
      if (request->is_command()) {
        if (server.write(request->address, request->command, now)) {
          model.on_response({}, now);
        } else {
          model.on_failure(true, now);
        }
        continue;
      }
      EXPECT_LE(request->count, MAX_READ);
      std::vector<uint16_t> regs(request->count);
      if (server.read(request->address, request->count, regs.data(), now)) {
        if (damage) damage(request->address, regs);
        model.on_response(regs, now);
      } else {
        model.on_failure(true, now);
      }
    }
    FAIL() << "the screen never stops asking";
  }
  void round() {
    now += ScreenModel::POLL_MS;
    exchange();
  }
  uint32_t now = 1000;
  FakeStorage storage;
  FakeCamper camper;
  ProbeRegistry registry{storage};
  Settings settings{storage};
  HistoryStore history;
  PumpOutput pump{[this](bool on) { pump_pin = on; }};
  bool pump_pin = false;
  IoServer server{registry, settings, history, pump};
  ScreenModel model;
  std::function<void(uint16_t, std::vector<uint16_t> &)> damage;
};

TEST_F(LinkTest, TheScreenSeesWhatTheIoNodeKnows) {
  camper.battery.set_value(0, 12.85, now);
  camper.gps.set_value(0, 50.8503396, now);
  camper.gps.set_value(1, -4.3517103, now);
  registry.set_offset(1, 0, -0.05);
  server.state.main_on = server.state.main_known = true;
  server.state.alarms = 5;
  server.state.new_firmware = "1.1.0";
  server.state.update = UpdateState::AVAILABLE;
  EXPECT_FALSE(model.connected(now));
  exchange();
  ASSERT_TRUE(model.ready());
  EXPECT_TRUE(model.connected(now));
  ASSERT_EQ(model.channels().size(), 8u);
  const ChannelView &b = model.channels()[0];
  EXPECT_EQ(b.probe_name, "Leisure battery");
  EXPECT_EQ(b.name, "Voltage");
  EXPECT_EQ(b.probe_id(), 1);
  EXPECT_TRUE(b.on_home);
  EXPECT_NEAR(b.reading.value, 12.80, 1e-6);
  EXPECT_NEAR(b.offset, -0.05, 1e-6);
  EXPECT_DOUBLE_EQ(model.find(Role::POSITION_LATITUDE)->reading.value, 50.8503396);
  EXPECT_DOUBLE_EQ(model.find(Role::POSITION_LONGITUDE)->reading.value, -4.3517103);
  EXPECT_EQ(model.find(Role::GAS_LEVEL)->reading.status, Status::NO_DATA);
  EXPECT_TRUE(std::isnan(model.find(Role::GAS_LEVEL)->reading.value));
  EXPECT_TRUE(model.channels()[1].bluetooth);
  EXPECT_TRUE(model.flag(FLAG_MAIN_ON));
  EXPECT_EQ(model.alarms(now), 5);
  EXPECT_EQ(model.epoch(), 1798300000);
  EXPECT_EQ(model.firmware(), "1.0.0");
  EXPECT_EQ(model.new_firmware(), "1.1.0");
  EXPECT_EQ(model.update_state(), UpdateState::AVAILABLE);
}
TEST_F(LinkTest, AllFlagsArrive) {
  settings.set_low_battery(true);
  pump.set_feature(true);
  pump.command(true, now);
  server.state.wifi = server.state.mqtt = server.state.dev_upload = true;
  exchange();
  EXPECT_EQ(model.flags(),
            FLAG_PUMP_FEATURE | FLAG_PUMP_ON | FLAG_LOW_BATTERY | FLAG_WIFI | FLAG_MQTT | FLAG_DEV_UPLOAD);
  EXPECT_EQ(model.pump_remaining(), 600);
  EXPECT_TRUE(model.settings().low_battery());
}
TEST_F(LinkTest, SwitchingAProbeOffUpdatesTheLayout) {
  exchange();
  const auto layout = model.layout_version();
  round();
  EXPECT_EQ(model.layout_version(), layout);  // nothing changed: no rebuild
  model.send(Command::SET_PROBE_ENABLED, 5, 0);
  exchange();
  round();
  EXPECT_NE(model.layout_version(), layout);
  EXPECT_EQ(model.find(Role::GAS_LEVEL), nullptr);
  EXPECT_EQ(model.channels()[6].reading.status, Status::DISABLED);
}
TEST_F(LinkTest, SettingsTravelBothWaysAndAreCheckedByTheIoNode) {
  int changes = 0;
  server.on_settings_changed = [&] { changes++; };
  exchange();
  model.send(Command::SET_SETTING, static_cast<uint16_t>(SettingId::SCREEN_OFF_S), 120);
  exchange();
  EXPECT_EQ(model.settings().get(SettingId::SCREEN_OFF_S), 120);
  EXPECT_FALSE(model.take_rejected());
  model.send(Command::SET_SETTING, static_cast<uint16_t>(SettingId::SCREEN_OFF_S), 1);
  exchange();
  EXPECT_TRUE(model.take_rejected());
  EXPECT_FALSE(model.take_rejected());  // reported once
  EXPECT_EQ(settings.get(SettingId::SCREEN_OFF_S), 120);
  model.send(Command::APPLY_PRESET, 0, 1);
  model.send(Command::SET_OFFSET, history_key(1, 0), -250);
  exchange();
  EXPECT_EQ(settings.preset(), Preset::SAVER);
  EXPECT_NEAR(registry.offset(0, 0), -0.25, 1e-9);
  model.send(Command::RESTORE_DEFAULTS, 0, 0);
  exchange();
  EXPECT_EQ(settings.preset(), Preset::NORMAL);
  EXPECT_EQ(changes, 4);
}
TEST_F(LinkTest, ThePumpIsRefusedByTheIoNodeWhenTheFeatureIsOff) {
  model.send(Command::SET_PUMP, 0, 1);  // as if a faulty screen sent it anyway
  exchange();
  EXPECT_TRUE(model.take_rejected());
  EXPECT_FALSE(pump_pin);
}
TEST_F(LinkTest, OnlyAnUnannouncedSilenceStopsThePump) {
  pump.set_feature(true);
  model.send(Command::SET_PUMP, 0, 1);
  exchange();
  EXPECT_TRUE(pump_pin);
  model.send(Command::SCREEN_SLEEPS);
  now += 2000;
  // The announcement is the last thing sent before the screen sleeps.
  auto request = model.next(now);
  ASSERT_TRUE(request && request->is_command());
  EXPECT_TRUE(server.write(request->address, request->command, now));
  model.on_response({}, now);
  now += IoServer::LINK_TIMEOUT_MS + 1;
  server.tick(now);
  EXPECT_FALSE(server.screen_active());
  EXPECT_TRUE(pump_pin);
  exchange();  // the screen is awake again
  EXPECT_TRUE(server.screen_active());
  now += IoServer::LINK_TIMEOUT_MS + 1;
  server.tick(now);  // now it vanished without a word
  EXPECT_FALSE(pump_pin);
}
TEST_F(LinkTest, GraphArrivesCompletely) {
  const HistoryKey key = history_key(1, 0);
  for (int m = 0; m < 600; m++) history.sample(key, Quantity::VOLTAGE, 12 + m * 0.001, 1798300000 - (599 - m) * 60);
  exchange();
  for (uint8_t r = 0; r < RANGE_COUNT; r++) {
    const auto range = static_cast<Range>(r);
    model.request_graph(key, range);
    EXPECT_FALSE(model.graph());
    exchange();
    ASSERT_TRUE(model.graph()) << RANGES[r].name;
    EXPECT_EQ(model.graph()->range, range);
    if (range != Range::DAILY_YIELD) {
      EXPECT_EQ(model.graph()->end, 1798300000);
      EXPECT_EQ(model.graph()->points, history.read(key, range, 1798300000));
    }
  }
}
TEST_F(LinkTest, ANewGraphRequestReplacesTheOldOne) {
  exchange();
  model.request_graph(history_key(1, 0), Range::MONTH);
  for (int i = 0; i < 3; i++) {  // selection, header, first part
    auto q = model.next(now);
    ASSERT_TRUE(q);
    if (q->is_command()) {
      server.write(q->address, q->command, now);
      model.on_response({}, now);
    } else {
      std::vector<uint16_t> regs(q->count);
      ASSERT_TRUE(server.read(q->address, q->count, regs.data(), now));
      model.on_response(regs, now);
    }
  }
  model.request_graph(history_key(2, 0), Range::HOUR);
  exchange();
  ASSERT_TRUE(model.graph());
  EXPECT_EQ(model.graph()->key, history_key(2, 0));
  EXPECT_EQ(model.graph()->points.size(), 60u);
}
TEST_F(LinkTest, DifferentFirmwareGivesAWarningInsteadOfWrongValues) {
  damage = [](uint16_t address, std::vector<uint16_t> &regs) {
    if (address == REG_OVERVIEW) regs[OV_VERSION] = 99;
  };
  exchange();
  EXPECT_TRUE(model.version_mismatch());
  EXPECT_FALSE(model.ready());
  EXPECT_TRUE(model.channels().empty());
  damage = nullptr;
  round();
  EXPECT_FALSE(model.version_mismatch());
  EXPECT_TRUE(model.ready());
}
TEST_F(LinkTest, DamagedAnswersAreAskedAgain) {
  int broken = 3;
  damage = [&](uint16_t, std::vector<uint16_t> &regs) {
    if (broken > 0 && broken--) regs.pop_back();
  };
  exchange();
  EXPECT_TRUE(model.ready());
}
TEST_F(LinkTest, LostLinkIsAnAlarm) {
  exchange();
  EXPECT_EQ(model.alarms(now), 0);
  now += ScreenModel::LINK_TIMEOUT_MS;
  EXPECT_FALSE(model.connected(now));
  EXPECT_EQ(model.alarms(now), alarm_bit(Alarm::LINK_LOST));
  ASSERT_TRUE(model.next(now));
  EXPECT_FALSE(model.next(now));  // one request at a time
  model.on_failure(false, now);
  round();
  EXPECT_TRUE(model.connected(now));
}
TEST_F(LinkTest, ServerRefusesNonsense) {
  uint16_t out[MAX_READ + 1];
  EXPECT_FALSE(server.read(0, 0, out, now));
  EXPECT_FALSE(server.read(0, MAX_READ + 1, out, now));
  EXPECT_FALSE(server.read(0x0800 + 0x3000, 1, out, now));
  EXPECT_FALSE(server.read(REG_HISTORY, 8, out, now));  // nothing selected yet
  EXPECT_FALSE(server.read(OV_COUNT - 1, 2, out, now));
  const uint16_t regs[] = {99, 0, 0, 0};
  EXPECT_FALSE(server.write(REG_COMMAND, regs, now));
  EXPECT_FALSE(server.write(REG_SETTINGS, regs, now));
  EXPECT_FALSE(server.write(REG_COMMAND, std::span(regs).first(3), now));
  for (auto [command, a, b] : std::vector<std::tuple<Command, uint16_t, int32_t>>{
           {Command::SELECT_HISTORY, 8, 5}, {Command::SELECT_HISTORY, 256, 0}, {Command::SET_TIME, 0, 5},
           {Command::SET_SETTING, 200, 0}, {Command::SET_PROBE_ENABLED, 40, 1}, {Command::APPLY_PRESET, 0, 2},
           {Command::RESTORE_DEFAULTS, 0, 9}, {Command::CHECK_UPDATE, 0, 0}}) {
    uint16_t r[COMMAND_REGS] = {static_cast<uint16_t>(command), a};
    put32(r, 2, static_cast<uint32_t>(b));
    EXPECT_FALSE(server.write(REG_COMMAND, r, now)) << static_cast<int>(command);
  }
}
TEST_F(LinkTest, HardwareActionsArePassedOn) {
  std::vector<std::string> log;
  server.on_set_time = [&](int64_t t) { log.push_back("time " + std::to_string(t)); };
  server.on_check_update = [&] { log.push_back("check"); };
  server.on_install_update = [&] { log.push_back("install"); };
  server.on_dev_upload = [&](bool on) { log.push_back(on ? "upload" : "closed"); };
  server.on_refresh = [&] { log.push_back("refresh"); };
  // After January 2038 the time no longer fits in a signed 32 bit number.
  const uint32_t late = 2200000000u;
  model.send(Command::SET_TIME, 0, static_cast<int32_t>(late));
  model.send(Command::CHECK_UPDATE);
  model.send(Command::INSTALL_UPDATE);
  model.send(Command::DEV_UPLOAD, 0, 1);
  model.send(Command::REFRESH);
  exchange();
  EXPECT_EQ(log, (std::vector<std::string>{"time 2200000000", "check", "install", "upload", "refresh"}));
}
TEST(Protocol, TextIsCutBetweenCharacters) {
  uint16_t regs[2];
  put_text(regs, 0, 2, "abc\xC3\xA9");  // the 2 byte letter does not fit completely
  EXPECT_EQ(get_text(regs, 0, 2), "abc");
  put_text(regs, 0, 2, nullptr);
  EXPECT_EQ(get_text(regs, 0, 2), "");
  put_text(regs, 0, 2, "abcd");
  EXPECT_EQ(get_text(regs, 0, 2), "abcd");
}
TEST(Protocol, TablesDoNotOverlap) {
  EXPECT_LE(REG_OVERVIEW + OV_COUNT, REG_VALUES);
  EXPECT_LE(REG_VALUES + MAX_ROWS * VALUE_ROW, REG_DESCRIPTIONS);
  EXPECT_LE(REG_DESCRIPTIONS + MAX_ROWS * DESCRIPTION_ROW, REG_SETTINGS);
  EXPECT_LE(REG_SETTINGS + SETTING_COUNT * 2, REG_COMMAND);
  EXPECT_LE(REG_COMMAND + COMMAND_REGS, REG_HISTORY);
}

// ---- Home Assistant ----------------------------------------------------------

struct MqttTest : LinkTest {
  const MqttMessage *find(const std::vector<MqttMessage> &all, const std::string &part) {
    for (const auto &m : all) {
      if (m.topic.find(part) != std::string::npos) return &m;
    }
    return nullptr;
  }
  MqttOptions options;
};
TEST_F(MqttTest, NothingCanEverBeSwitchedFromThePhone) {
  options.pump = options.send_location = true;
  for (const auto &m : discovery_messages(registry, options)) {
    EXPECT_EQ(m.payload.find("command"), std::string::npos) << m.topic;
    EXPECT_TRUE(m.topic.starts_with("homeassistant/sensor/") || m.topic.starts_with("homeassistant/binary_sensor/") ||
                m.topic.starts_with("homeassistant/device_tracker/"));
    EXPECT_TRUE(m.retain);
  }
}
TEST_F(MqttTest, EveryEnabledProbeIsOfferedAndDisabledOnesAreRemoved) {
  registry.set_enabled(5, false);
  const auto all = discovery_messages(registry, options);
  const auto *battery = find(all, "/p1c0/");
  ASSERT_TRUE(battery);
  EXPECT_NE(battery->payload.find("\"unit_of_measurement\":\"V\""), std::string::npos);
  EXPECT_NE(battery->payload.find("\"expire_after\":900"), std::string::npos);
  EXPECT_NE(find(all, "/p2c1/")->payload.find("total_increasing"), std::string::npos);
  EXPECT_NE(find(all, "binary_sensor/camper/p4c0/"), nullptr);
  EXPECT_EQ(find(all, "/p5c0/")->payload, "");
  EXPECT_EQ(find(all, "/pump/")->payload, "");
  EXPECT_NE(find(all, "/main/")->payload, "");
}
TEST_F(MqttTest, StateHasNoOldOrFaultyValues) {
  camper.battery.set_value(0, 12.849, now);
  camper.gas.set_fault(0, now);
  registry.set_enabled(6, false);
  const auto m = state_message(registry, true, false, 0b0101, now);
  EXPECT_EQ(m.payload,
            "{\"p1c0\":12.85,\"p2c0\":null,\"p2c1\":null,\"p4c0\":null,\"p5c0\":null,"
            "\"main\":1,\"pump\":0,\"alarm0\":1,\"alarm1\":0,\"alarm2\":1,\"alarm3\":0}");
}
TEST_F(MqttTest, LocationIsPrivateByDefault) {
  camper.gps.set_value(0, 50.85, now);
  camper.gps.set_value(1, 4.35, now);
  EXPECT_EQ(find(discovery_messages(registry, options), "device_tracker")->payload, "");
  const auto off = location_messages(registry, false, now);
  ASSERT_EQ(off.size(), 1u);
  EXPECT_EQ(off[0].payload, "");  // deletes what the broker still had
  EXPECT_TRUE(off[0].retain);
  const std::string state = state_message(registry, false, false, 0, now).payload;
  EXPECT_EQ(state.find("50.85"), std::string::npos);
  EXPECT_EQ(state.find("p3c"), std::string::npos);

  options.send_location = true;
  EXPECT_NE(find(discovery_messages(registry, options), "device_tracker")->payload, "");
  const auto on = location_messages(registry, true, now);
  ASSERT_EQ(on.size(), 1u);
  EXPECT_EQ(on[0].payload, "{\"latitude\":50.850000,\"longitude\":4.350000,\"gps_accuracy\":10}");
  EXPECT_TRUE(location_messages(registry, true, now + 10000000).empty());  // keep the last known position
  registry.set_enabled(3, false);
  EXPECT_EQ(location_messages(registry, true, now)[0].payload, "");
}
TEST_F(MqttTest, TextIsEscaped) {
  options.firmware = "a\"b\\c\n";
  EXPECT_NE(discovery_messages(registry, options)[0].payload.find("\"sw_version\":\"a\\\"b\\\\c\""), std::string::npos);
}
