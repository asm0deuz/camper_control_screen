"""camper_sim: the panel on a PC, with simulated probes instead of a camper.

Used by: screen-sim.yaml, only for development. It runs the real I/O server and the
real screen model in one program and connects them without a cable, so the pages show
exactly what the camper would, from simulated measurements.
"""

import esphome.codegen as cg
from esphome.components.sdl.display import Sdl
from esphome.components.lvgl.lvcode import LvglComponent
import esphome.config_validation as cv
from esphome.const import CONF_ID

DEPENDENCIES = ["lvgl", "camper_ui"]
AUTO_LOAD = ["camper_core"]

CONF_LVGL_ID = "lvgl_id"
CONF_SDL_ID = "sdl_id"
CamperSim = cg.global_ns.namespace("camper").class_("CamperSim", cg.Component)

CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(CamperSim),
        cv.GenerateID(CONF_LVGL_ID): cv.use_id(LvglComponent),
        cv.GenerateID(CONF_SDL_ID): cv.use_id(Sdl),
    }
).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    """Create the simulator on the given LVGL screen."""
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_lvgl(await cg.get_variable(config[CONF_LVGL_ID])))
    cg.add(var.set_display(await cg.get_variable(config[CONF_SDL_ID])))
