"""camper_io: connects camper_core to the hardware.

Used by: camper.yaml and the files in packages/. Each file in packages/probes/ adds
its own entries to the `probes` list; ESPHome joins the lists.
"""

from pathlib import Path

import esphome.codegen as cg
from esphome import pins
from esphome.components import (
    binary_sensor,
    esp32,
    esp32_ble_tracker,
    gps,
    sensor,
    uart,
    voltage_sampler,
)
from esphome.components.http_request.update import HttpRequestUpdate
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_NAME, CONF_SENSOR
from esphome.core import CORE

DEPENDENCIES = ["esp32", "uart", "mqtt", "wifi", "camper_upload", "camper_wifi"]
AUTO_LOAD = ["camper_core", "sensor", "binary_sensor", "voltage_sampler"]

camper_ns = cg.global_ns.namespace("camper")
UploadGate = camper_ns.class_("UploadGate", cg.Component)
CamperWifi = camper_ns.class_("CamperWifi", cg.Component)
CamperIo = camper_ns.class_("CamperIo", cg.Component)
ValueProbe = camper_ns.class_("ValueProbe")
ProbeInfo = camper_ns.struct("ProbeInfo")
Channel = camper_ns.struct("Channel")
Quantity = camper_ns.enum("Quantity", is_class=True)
Role = camper_ns.enum("Role", is_class=True)
Transport = camper_ns.enum("Transport", is_class=True)
Schedule = camper_ns.enum("Schedule", is_class=True)

# Names as written in YAML. They match the enums in camper_core/probe.h.
QUANTITIES = {
    n.lower(): getattr(Quantity, n)
    for n in "VOLTAGE CURRENT POWER ENERGY TEMPERATURE LEVEL CONTACT STATE SPEED "
    "ALTITUDE COUNT LATITUDE LONGITUDE CHARGE DURATION".split()
}
ROLES = {
    n.lower(): getattr(Role, n)
    for n in "NONE LEISURE_VOLTAGE STARTER_VOLTAGE FRESH_LEVEL WASTE_LEVEL GAS_LEVEL "
    "INSIDE_TEMPERATURE OUTSIDE_TEMPERATURE SOLAR_POWER SOLAR_YIELD_TODAY "
    "POSITION_LATITUDE POSITION_LONGITUDE GPS_SPEED BATTERY_LEVEL".split()
}
# How often a probe is read, and thus when its values count as stale.
SCHEDULES = {
    "fast": Schedule.FAST,  # Settings > Power > Read wired every
    "tank": Schedule.TANK,  # Settings > Power > Read tanks every
    "bluetooth": Schedule.BLUETOOTH,  # Settings > Power > Bluetooth scan every
    "gas": Schedule.GAS,  # Settings > Power > Read gas every; by Bluetooth
    "gps": Schedule.GPS,  # Settings > Power > GPS when parked / moving
}

CONF_PROBES = "probes"
CONF_CHANNELS = "channels"
CONF_NUMBER = "number"
CONF_QUANTITY = "quantity"
CONF_ROLE = "role"
CONF_MIN = "min"
CONF_MAX = "max"
CONF_ON_HOME = "on_home"
CONF_HISTORY = "history"
CONF_SCHEDULE = "schedule"
CONF_POLL = "poll"
CONF_ENABLED = "enabled_by_default"
CONF_CONTACT_TANKS = "contact_tanks"
CONF_PROBE = "probe"
CONF_COMMON_PIN = "common_pin"
CONF_DRIVE_PIN = "drive_pin"
CONF_CONTACTS = "contacts"
CONF_MAIN_INPUT = "main_input"
CONF_PUMP_PIN = "pump_pin"
CONF_BUZZER_PIN = "buzzer_pin"
CONF_GPS_ID = "gps_id"
CONF_GPS_PROBE = "gps_probe"
CONF_UPDATE_ID = "update_id"
CONF_UPLOAD_GATE_ID = "upload_gate_id"
CONF_CAMPER_WIFI_ID = "camper_wifi_id"
CONF_VERSION = "version"
CONF_DISPLAY_UART = "display_uart"

CHANNEL_SCHEMA = cv.Schema(
    {
        # Longer names do not fit on the pages.
        cv.Required(CONF_NAME): cv.All(cv.string_strict, cv.Length(min=1, max=15)),
        cv.Required(CONF_QUANTITY): cv.enum(QUANTITIES, lower=True),
        cv.Optional(CONF_ROLE, default="none"): cv.enum(ROLES, lower=True),
        cv.Required(CONF_MIN): cv.float_,
        cv.Required(CONF_MAX): cv.float_,
        cv.Optional(CONF_ON_HOME, default=False): cv.boolean,
        cv.Optional(CONF_HISTORY, default=True): cv.boolean,
        # Leave out for channels that C++ fills, such as tanks with contacts and GPS.
        cv.Optional(CONF_SENSOR): cv.use_id(sensor.Sensor),
    }
)

PROBE_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(ValueProbe),
        # Settings, offsets and history are stored under this number: never reuse one.
        cv.Required(CONF_NUMBER): cv.int_range(min=1, max=31),
        cv.Required(CONF_NAME): cv.All(cv.string_strict, cv.Length(min=1, max=19)),
        cv.Required(CONF_SCHEDULE): cv.enum(SCHEDULES, lower=True),
        cv.Optional(CONF_ENABLED, default=True): cv.boolean,
        # Components with `update_interval: never` that are read on this schedule.
        cv.Optional(CONF_POLL, default=[]): cv.ensure_list(
            cv.use_id(cg.PollingComponent)
        ),
        cv.Required(CONF_CHANNELS): cv.All(
            cv.ensure_list(CHANNEL_SCHEMA), cv.Length(min=1, max=8)
        ),
    }
)

CONTACT_TANK_SCHEMA = cv.Schema(
    {
        cv.Required(CONF_PROBE): cv.use_id(ValueProbe),
        cv.Required(CONF_COMMON_PIN): pins.gpio_output_pin_schema,
        cv.Required(CONF_DRIVE_PIN): pins.gpio_output_pin_schema,
        # Lowest first, at equal distances, the last one at 100 %.
        cv.Required(CONF_CONTACTS): cv.All(
            cv.ensure_list(cv.use_id(voltage_sampler.VoltageSampler)),
            cv.Length(min=1, max=4),
        ),
    }
)


def _unique_numbers(config):
    """Refuse two probes with the same number: they would share their history."""
    seen = {}
    for probe in config[CONF_PROBES]:
        number = probe[CONF_NUMBER]
        if number in seen:
            raise cv.Invalid(
                f"Probes '{seen[number]}' and '{probe[CONF_NAME]}' both use number {number}"
            )
        seen[number] = probe[CONF_NAME]
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(CamperIo),
            cv.Required(CONF_VERSION): cv.All(cv.string_strict, cv.Length(max=16)),
            cv.Optional(CONF_PROBES, default=[]): cv.ensure_list(PROBE_SCHEMA),
            cv.Optional(CONF_CONTACT_TANKS, default=[]): cv.ensure_list(CONTACT_TANK_SCHEMA),
            cv.Required(CONF_MAIN_INPUT): cv.use_id(binary_sensor.BinarySensor),
            cv.Required(CONF_PUMP_PIN): pins.gpio_output_pin_schema,
            cv.Required(CONF_BUZZER_PIN): pins.gpio_output_pin_schema,
            cv.Optional(CONF_GPS_ID): cv.use_id(gps.GPS),
            cv.Optional(CONF_GPS_PROBE): cv.use_id(ValueProbe),
            cv.GenerateID(esp32_ble_tracker.CONF_ESP32_BLE_ID): cv.use_id(
                esp32_ble_tracker.ESP32BLETracker
            ),
            cv.Required(CONF_DISPLAY_UART): cv.use_id(uart.UARTComponent),
            cv.Required(CONF_UPDATE_ID): cv.use_id(HttpRequestUpdate),
            cv.GenerateID(CONF_UPLOAD_GATE_ID): cv.use_id(UploadGate),
            cv.GenerateID(CONF_CAMPER_WIFI_ID): cv.use_id(CamperWifi),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    _unique_numbers,
)

async def to_code(config):
    """Generate the setup calls for the hub, its probes and its pins."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_version(config[CONF_VERSION]))

    for probe in config[CONF_PROBES]:
        channels = [
            cg.StructInitializer(
                Channel,
                ("name", c[CONF_NAME]),
                ("quantity", c[CONF_QUANTITY]),
                ("role", c[CONF_ROLE]),
                ("min", c[CONF_MIN]),
                ("max", c[CONF_MAX]),
                ("on_home", c[CONF_ON_HOME]),
                ("history", c[CONF_HISTORY]),
            )
            for c in probe[CONF_CHANNELS]
        ]
        # The hub keeps the channel table; probes only refer to it.
        bluetooth = probe[CONF_SCHEDULE] in ("bluetooth", "gas")
        info = cg.StructInitializer(
            ProbeInfo,
            ("id", probe[CONF_NUMBER]),
            ("name", probe[CONF_NAME]),
            ("transport", Transport.BLUETOOTH if bluetooth else Transport.WIRED),
        )
        pvar = cg.new_Pvariable(
            probe[CONF_ID], info, camper_ns.keep_channels(cg.ArrayInitializer(*channels))
        )
        cg.add(var.add_probe(pvar, probe[CONF_SCHEDULE], probe[CONF_ENABLED]))
        for poll in probe[CONF_POLL]:
            cg.add(var.add_poll(pvar, await cg.get_variable(poll)))
        for index, c in enumerate(probe[CONF_CHANNELS]):
            if CONF_SENSOR in c:
                cg.add(
                    var.connect_sensor(
                        pvar, index, await cg.get_variable(c[CONF_SENSOR])
                    )
                )

    for tank in config[CONF_CONTACT_TANKS]:
        cg.add(
            var.add_contact_tank(
                await cg.get_variable(tank[CONF_PROBE]),
                await cg.gpio_pin_expression(tank[CONF_COMMON_PIN]),
                await cg.gpio_pin_expression(tank[CONF_DRIVE_PIN]),
                cg.ArrayInitializer(
                    *[await cg.get_variable(c) for c in tank[CONF_CONTACTS]]
                ),
            )
        )

    cg.add(var.set_main_input(await cg.get_variable(config[CONF_MAIN_INPUT])))
    cg.add(var.set_display_uart(await cg.get_variable(config[CONF_DISPLAY_UART])))
    cg.add(var.set_pump_pin(await cg.gpio_pin_expression(config[CONF_PUMP_PIN])))
    cg.add(var.set_buzzer_pin(await cg.gpio_pin_expression(config[CONF_BUZZER_PIN])))
    cg.add(
        var.set_ble_tracker(
            await cg.get_variable(config[esp32_ble_tracker.CONF_ESP32_BLE_ID])
        )
    )
    cg.add(var.set_update(await cg.get_variable(config[CONF_UPDATE_ID])))
    cg.add(var.set_wifi(await cg.get_variable(config[CONF_CAMPER_WIFI_ID])))
    cg.add(var.set_upload_gate(await cg.get_variable(config[CONF_UPLOAD_GATE_ID])))
    if CONF_GPS_ID in config and CONF_GPS_PROBE in config:
        cg.add(
            var.set_gps(
                await cg.get_variable(config[CONF_GPS_ID]),
                await cg.get_variable(config[CONF_GPS_PROBE]),
            )
        )
        gps.request_field_age()  # needed to tell a new fix from an old one

    # The graph data gets its own flash partition, so that firmware updates and
    # settings never touch it. 5 MB holds more than 31 days for 40 channels.
    # 0x40 is the first type number ESP-IDF leaves free for applications.
    esp32.add_partition("history", 0x40, 0x00, 0x500000)

    if "victron_ble" in CORE.loaded_integrations:
        cg.add_cxx_build_flag(f"-include{Path(__file__).parent / 'victron_compat.h'}")
