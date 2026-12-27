"""camper_core: all decisions and calculations of the camper panel, in plain C++.

Used by: both nodes (camper_io on the I/O node, camper_screen on the screen node).

Nothing in this folder may include an ESPHome or ESP32 header. That rule is what
lets tests/ compile and run the same files on a PC. ESPHome only compiles files
that sit directly in a component folder, so keep this folder flat.
"""

import esphome.config_validation as cv

CONFIG_SCHEMA = cv.Schema({})


async def to_code(config):
    """Nothing to generate: this component only contributes C++ sources."""
