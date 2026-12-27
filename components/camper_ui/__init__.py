"""camper_ui: the pages of the panel, drawn with LVGL from C++.

Used by: camper_screen (the real screen) and camper_sim (the simulator). Contains no
hardware access. ESPHome's LVGL component runs the library and the touch input; the
pages are C++ because their content follows from the list of probes.
"""

from esphome.components.lvgl import defines as lv
import esphome.config_validation as cv

DEPENDENCIES = ["lvgl"]
AUTO_LOAD = ["camper_core"]

# Sizes used by the pages, see ui.h.
FONTS = ("montserrat_16", "montserrat_20", "montserrat_28", "montserrat_48")


def _request_features(config):
    """ESPHome only compiles the LVGL parts it sees in YAML, so ask for ours."""
    lv.add_lv_use("label", "button", "switch", "bar", "chart", "flex")
    lv.get_lv_fonts_used().update(FONTS)
    return config


CONFIG_SCHEMA = cv.Schema({})
FINAL_VALIDATE_SCHEMA = _request_features


async def to_code(config):
    """Nothing to generate: camper_screen or camper_sim creates the pages."""
