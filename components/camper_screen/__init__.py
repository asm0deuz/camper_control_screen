"""camper_screen: connects the pages of camper_ui to the hardware of the screen node.

Used by: screen.yaml. The board packages (board-v3.yaml, board-v4.yaml) provide the
display, the touch panel and the output called `backlight`.
"""

import esphome.codegen as cg
from esphome.components import deep_sleep, modbus, output, touchscreen
from esphome.components.http_request.update import HttpRequestUpdate
from esphome.components.lvgl.lvcode import LvglComponent
from esphome.components.pcf85063.time import PCF85063Component
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32", "modbus", "lvgl", "camper_ui", "camper_upload", "wifi"]
AUTO_LOAD = ["camper_core"]

CONF_VERSION = "version"
CONF_LVGL_ID = "lvgl_id"
CONF_TOUCH_ID = "touch_id"
CONF_BACKLIGHT_ID = "backlight_id"
CONF_CLOCK_ID = "clock_id"
CONF_UPDATE_ID = "update_id"
CONF_UPLOAD_GATE_ID = "upload_gate_id"
CONF_DEEP_SLEEP_ID = "deep_sleep_id"

camper_ns = cg.global_ns.namespace("camper")
CamperScreen = camper_ns.class_(
    "CamperScreen",
    cg.Component,
    modbus.ModbusClientDevice,
    touchscreen.TouchListener,
)
UploadGate = camper_ns.class_("UploadGate", cg.Component)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(CamperScreen),
            cv.Required(CONF_VERSION): cv.All(cv.string_strict, cv.Length(max=16)),
            cv.GenerateID(CONF_LVGL_ID): cv.use_id(LvglComponent),
            cv.GenerateID(CONF_TOUCH_ID): cv.use_id(touchscreen.Touchscreen),
            cv.Required(CONF_BACKLIGHT_ID): cv.use_id(output.FloatOutput),
            cv.GenerateID(CONF_CLOCK_ID): cv.use_id(PCF85063Component),
            cv.GenerateID(CONF_UPDATE_ID): cv.use_id(HttpRequestUpdate),
            cv.GenerateID(CONF_UPLOAD_GATE_ID): cv.use_id(UploadGate),
            # Only set by a board that can be woken again. Without it the screen stays
            # in standby and the deep sleep settings are hidden.
            cv.Optional(CONF_DEEP_SLEEP_ID): cv.use_id(deep_sleep.DeepSleepComponent),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(modbus.modbus_device_schema(0x01))
)

FINAL_VALIDATE_SCHEMA = modbus.final_validate_modbus_device(
    "camper_screen", role="client"
)


async def to_code(config):
    """Generate the setup calls for the screen."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await modbus.register_modbus_client_device(var, config)
    cg.add(var.set_version(config[CONF_VERSION]))
    cg.add(var.set_lvgl(await cg.get_variable(config[CONF_LVGL_ID])))
    cg.add(var.set_backlight(await cg.get_variable(config[CONF_BACKLIGHT_ID])))
    cg.add(var.set_clock(await cg.get_variable(config[CONF_CLOCK_ID])))
    cg.add(var.set_update(await cg.get_variable(config[CONF_UPDATE_ID])))
    cg.add(var.set_upload_gate(await cg.get_variable(config[CONF_UPLOAD_GATE_ID])))
    touch = await cg.get_variable(config[CONF_TOUCH_ID])
    cg.add(touch.register_listener(var))
    if CONF_DEEP_SLEEP_ID in config:
        cg.add_define("CAMPER_DEEP_SLEEP")
        cg.add(var.set_deep_sleep(await cg.get_variable(config[CONF_DEEP_SLEEP_ID])))
