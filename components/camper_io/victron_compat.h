// victron_compat.h - makes the pinned victron_ble component compile with ESPHome 2026.12.
//
// Used by: the I/O node, only when a Victron probe is included. That component uses
// str_snprintf(), which ESPHome moved to alloc_helpers.h. __init__.py makes the
// compiler read this file before every C++ file. Remove both once victron_ble
// includes the header itself.
#pragma once

// Files of the ESP32 framework cannot find ESPHome's headers, and do not need this.
#if __has_include("esphome/core/alloc_helpers.h")
#include "esphome/core/alloc_helpers.h"
#endif
