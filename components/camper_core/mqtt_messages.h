// mqtt_messages.h - the messages that make the camper appear in Home Assistant.
//
// Used by: the I/O node. Home Assistant creates its entities from the "discovery"
// messages, which are built from the probe registry. A new probe therefore shows
// up on the phone by itself.
//
// View only: no message may ever contain a command topic. A unit test checks this.
#pragma once

#include <string>
#include <vector>

#include "probe_registry.h"

namespace camper {

struct MqttMessage {
  std::string topic;
  std::string payload;  // empty + retained = delete the stored message
  bool retain;
};

inline constexpr const char *TOPIC_STATE = "camper/state";
inline constexpr const char *TOPIC_STATUS = "camper/status";  // "online" or "offline"
inline constexpr const char *TOPIC_LOCATION = "camper/location";

struct MqttOptions {
  bool pump = false;           // the pump feature is on
  bool send_location = false;
  uint32_t expire_s = 900;     // Home Assistant shows "unavailable" after this time
  std::string firmware;
};

/// All discovery messages. For everything that is switched off, the message is
/// empty, which removes the entity from Home Assistant.
std::vector<MqttMessage> discovery_messages(const ProbeRegistry &registry, const MqttOptions &options);

/// Current values of all enabled probes in one message.
MqttMessage state_message(const ProbeRegistry &registry, bool main_on, bool pump_on, uint16_t alarms, uint32_t now_ms);

/// Current position, or an empty message that deletes the stored position if
/// sending is off. Nothing if sending is on but there is no trusted position; the
/// broker then keeps the last known one, which is what you want after a theft.
std::vector<MqttMessage> location_messages(const ProbeRegistry &registry, bool send_location, uint32_t now_ms);

}  // namespace camper
