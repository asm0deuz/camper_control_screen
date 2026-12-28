"""camper_roypow: reads a RoyPow or PowerUrus battery over Bluetooth.

Used by: packages/probes/powerurus.yaml. See camper_roypow.h for how it works.
"""

import esphome.codegen as cg
from esphome.components import ble_client
from esphome.components.camper_io import CONF_PROBE, ValueProbe, camper_ns
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["ble_client", "camper_io"]

CamperRoypow = camper_ns.class_(
    "CamperRoypow", cg.Component, ble_client.BLEClientNode
)

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(CamperRoypow),
            # Its channels must be in the order of CamperRoypow::Value.
            cv.Required(CONF_PROBE): cv.use_id(ValueProbe),
        }
    )
    .extend(ble_client.BLE_CLIENT_SCHEMA)
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    """Create the component and connect it to its battery and its probe."""
    var = cg.new_Pvariable(config[CONF_ID], await cg.get_variable(config[CONF_PROBE]))
    await cg.register_component(var, config)
    await ble_client.register_ble_node(var, config)
