"""camper_upload: keeps ESPHome's upload port closed until it is asked for.

Used by: both nodes. See camper_upload.h for how it works.
"""

import esphome.codegen as cg
from esphome.components.esphome.ota import ESPHomeOTAComponent
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32"]

CONF_OTA_ID = "ota_id"
UploadGate = cg.global_ns.namespace("camper").class_("UploadGate", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(UploadGate),
        cv.Required(CONF_OTA_ID): cv.use_id(ESPHomeOTAComponent),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    """Create the gate and tell it which upload component to hold back."""
    var = cg.new_Pvariable(config[CONF_ID], await cg.get_variable(config[CONF_OTA_ID]))
    await cg.register_component(var, config)
