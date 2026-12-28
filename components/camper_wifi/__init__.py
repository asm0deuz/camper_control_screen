"""camper_wifi: remembers the Wi-Fi network that was chosen on the panel.

Used by: camper_io. See camper_wifi.h for how it works.
"""

import esphome.codegen as cg
from esphome.components import wifi
import esphome.config_validation as cv
from esphome.const import CONF_ID
from esphome.core import CoroPriority, coroutine_with_priority

DEPENDENCIES = ["esp32", "wifi", "camper_core"]

CamperWifi = cg.global_ns.namespace("camper").class_("CamperWifi", cg.Component)

CONFIG_SCHEMA = cv.Schema({cv.GenerateID(): cv.declare_id(CamperWifi)}).extend(
    cv.COMPONENT_SCHEMA
)


# After repeated failed starts, ESPHome only starts what was created before its
# `safe_mode`. This must be part of that, or the repair upload has no network.
@coroutine_with_priority(CoroPriority.NETWORK_SERVICES)
async def to_code(config):
    """Create the component and ask ESPHome to keep and report search results."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    wifi.request_wifi_scan_results()
    wifi.request_wifi_scan_results_listener()
