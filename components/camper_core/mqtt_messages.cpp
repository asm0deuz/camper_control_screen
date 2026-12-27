// mqtt_messages.cpp - see mqtt_messages.h.
#include "mqtt_messages.h"

#include <cstdio>

#include "alarms.h"

namespace camper {

namespace {
/// Put quotes around text and escape what JSON does not allow.
std::string quoted(const std::string &text) {
  std::string out = "\"";
  for (const char c : text) {
    if (c == '"' || c == '\\') out += '\\';
    if (static_cast<unsigned char>(c) >= 0x20) out += c;
  }
  return out + "\"";
}

bool is_position(Quantity q) { return q == Quantity::LATITUDE || q == Quantity::LONGITUDE; }

/// Short name of a channel in the state message, for example "p3c1".
std::string field(const ProbeRegistry &registry, size_t index, uint8_t channel) {
  return "p" + std::to_string(registry.probe(index).info().id) + "c" + std::to_string(channel);
}

/// Home Assistant's class of a quantity, which gives it the right icon and graphs.
const char *device_class(Quantity q) {
  switch (q) {
    case Quantity::VOLTAGE: return "voltage";
    case Quantity::CURRENT: return "current";
    case Quantity::POWER: return "power";
    case Quantity::ENERGY: return "energy";
    case Quantity::TEMPERATURE: return "temperature";
    case Quantity::SPEED: return "speed";
    default: return nullptr;
  }
}

class Discovery {
 public:
  explicit Discovery(const MqttOptions &options) : options_(options) {}

  /// Add one entity. component: "sensor" or "binary_sensor". extra: more JSON
  /// fields, starting with a comma, or empty.
  void add(const char *component, const std::string &id, const std::string &name, const std::string &value_template,
           const std::string &extra, bool present) {
    const std::string topic = std::string("homeassistant/") + component + "/camper/" + id + "/config";
    if (!present) {
      messages.push_back({topic, "", true});
      return;
    }
    messages.push_back({topic,
                        "{\"name\":" + quoted(name) + ",\"unique_id\":\"camper_" + id + "\",\"state_topic\":\"" +
                            TOPIC_STATE + "\",\"value_template\":\"" + value_template + "\",\"expire_after\":" +
                            std::to_string(options_.expire_s) + extra + common() + "}",
                        true});
  }

  /// Fields every entity has: availability and the device it belongs to.
  std::string common() const {
    return std::string(",\"availability_topic\":\"") + TOPIC_STATUS +
           "\",\"device\":{\"identifiers\":[\"camper\"],\"name\":\"Camper\",\"model\":\"Hymer E700 panel\","
           "\"sw_version\":" +
           quoted(options_.firmware) + "}";
  }
  std::vector<MqttMessage> messages;

 private:
  const MqttOptions &options_;
};

constexpr const char *ON_OFF = ",\"payload_on\":\"1\",\"payload_off\":\"0\"";
}  // namespace

std::vector<MqttMessage> discovery_messages(const ProbeRegistry &registry, const MqttOptions &options) {
  Discovery d(options);
  for (size_t i = 0; i < registry.size(); i++) {
    const Probe &probe = registry.probe(i);
    for (uint8_t c = 0; c < probe.channels().size(); c++) {
      const Channel &channel = probe.channels()[c];
      if (is_position(channel.quantity)) continue;  // only sent as a location, see below
      const std::string id = field(registry, i, c);
      const std::string name = std::string(probe.info().name) + " " + channel.name;
      const std::string value = "{{ value_json." + id + " }}";
      if (channel.quantity == Quantity::CONTACT) {
        d.add("binary_sensor", id, name, value, ON_OFF, registry.enabled(i));
        continue;
      }
      std::string extra;
      if (const char *cls = device_class(channel.quantity)) extra += std::string(",\"device_class\":\"") + cls + "\"";
      const std::string unit = unit_of(channel.quantity);
      if (!unit.empty()) {
        extra += ",\"unit_of_measurement\":" + quoted(unit);
        // An energy counter that restarts every day needs this class for correct totals.
        extra += channel.quantity == Quantity::ENERGY ? ",\"state_class\":\"total_increasing\""
                                                      : ",\"state_class\":\"measurement\"";
      }
      d.add("sensor", id, name, value, extra, registry.enabled(i));
    }
  }
  d.add("binary_sensor", "main", "12V main", "{{ value_json.main }}", std::string(ON_OFF) + ",\"device_class\":\"power\"",
        true);
  d.add("binary_sensor", "pump", "Water pump", "{{ value_json.pump }}",
        std::string(ON_OFF) + ",\"device_class\":\"running\"", options.pump);
  // LINK_LOST only exists on the screen, so it is not offered here.
  for (uint8_t a = 0; a < static_cast<uint8_t>(Alarm::LINK_LOST); a++) {
    const std::string id = "alarm" + std::to_string(a);
    d.add("binary_sensor", id, alarm_name(static_cast<Alarm>(a)), "{{ value_json." + id + " }}",
          std::string(ON_OFF) + ",\"device_class\":\"problem\"", true);
  }
  const bool located = options.send_location && registry.has_role(Role::POSITION_LATITUDE);
  d.messages.push_back({"homeassistant/device_tracker/camper/location/config",
                        located ? std::string("{\"name\":\"Location\",\"unique_id\":\"camper_location\","
                                              "\"source_type\":\"gps\",\"json_attributes_topic\":\"") +
                                      TOPIC_LOCATION + "\"" + d.common() + "}"
                                : "",
                        true});
  return d.messages;
}

MqttMessage state_message(const ProbeRegistry &registry, bool main_on, bool pump_on, uint16_t alarms, uint32_t now_ms) {
  std::string json = "{";
  char number[32];
  for (size_t i = 0; i < registry.size(); i++) {
    if (!registry.enabled(i)) continue;
    const auto channels = registry.probe(i).channels();
    for (uint8_t c = 0; c < channels.size(); c++) {
      if (is_position(channels[c].quantity)) continue;
      const Reading r = registry.read(i, c, now_ms);
      // null makes Home Assistant show "unknown" instead of an old value.
      if (r.status == Status::OK) {
        snprintf(number, sizeof(number), "%.*f", decimals_of(channels[c].quantity), r.value);
      } else {
        snprintf(number, sizeof(number), "null");
      }
      json += "\"" + field(registry, i, c) + "\":" + number + ",";
    }
  }
  json += std::string("\"main\":") + (main_on ? "1" : "0") + ",\"pump\":" + (pump_on ? "1" : "0");
  for (uint8_t a = 0; a < static_cast<uint8_t>(Alarm::LINK_LOST); a++)
    json += ",\"alarm" + std::to_string(a) + "\":" + ((alarms >> a) & 1 ? "1" : "0");
  return {TOPIC_STATE, json + "}", true};
}

std::vector<MqttMessage> location_messages(const ProbeRegistry &registry, bool send_location, uint32_t now_ms) {
  if (!send_location || !registry.has_role(Role::POSITION_LATITUDE)) return {{TOPIC_LOCATION, "", true}};
  const Reading lat = registry.read_role(Role::POSITION_LATITUDE, now_ms);
  const Reading lon = registry.read_role(Role::POSITION_LONGITUDE, now_ms);
  if (lat.status != Status::OK || lon.status != Status::OK) return {};
  char json[96];
  // 10 m is a usual accuracy for this kind of receiver with a clear view of the sky.
  snprintf(json, sizeof(json), "{\"latitude\":%.6f,\"longitude\":%.6f,\"gps_accuracy\":10}", lat.value, lon.value);
  return {{TOPIC_LOCATION, json, true}};
}

}  // namespace camper
