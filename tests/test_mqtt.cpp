// Tests of the messages to Home Assistant.
#include <gtest/gtest.h>

#include "fakes.h"
#include "mqtt_messages.h"

using namespace camper;

struct MqttTest : testing::Test {
  MqttTest() {
    for (auto *p : camper.all()) registry.add(p);
    registry.begin();
  }

  const MqttMessage *find(const std::vector<MqttMessage> &all, const std::string &part) {
    for (const auto &m : all) {
      if (m.topic.find(part) != std::string::npos) return &m;
    }
    return nullptr;
  }
  uint32_t now = 1000;
  FakeStorage storage;
  FakeCamper camper;
  ProbeRegistry registry{storage};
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
  EXPECT_NE(find(all, "/sensor/camper/p4c0/"), nullptr);  // the waste tank, in %
  EXPECT_EQ(find(all, "/p5c0/")->payload, "");
  EXPECT_EQ(find(all, "/pump/")->payload, "");
  EXPECT_NE(find(all, "/main/")->payload, "");
}
TEST_F(MqttTest, AYesOrNoValueIsABinarySensor) {
  static constexpr Channel DOOR[] = {{"Door", Quantity::CONTACT, Role::NONE, 0, 1}};
  ValueProbe door{{20, "Door"}, DOOR};
  registry.add(&door);
  const auto all = discovery_messages(registry, options);
  EXPECT_NE(find(all, "/binary_sensor/camper/p20c0/"), nullptr);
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
