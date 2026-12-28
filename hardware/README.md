# 3D-printed parts

Not designed yet: the parts must fit the old cutout, so they wait for these measurements.

| Measure | Value (mm) |
|---|---|
| Cutout in the wall: width, height, corner radius | |
| Outside of the old panel: width, height | |
| Screw holes: positions from the cutout, diameter | |
| Wall thickness | |
| Free depth behind the wall | |
| Real display: outside, thickness, mounting holes | |
| 12V rocker: cutout | |

Also take a photo straight from the front, with a ruler in view.

## Planned parts

| Part | Purpose |
|---|---|
| Front border | Covers the cutout, frames the display (outside 133.5 x 84 mm, visible glass 118.5 x 77.6 mm, picture 108 x 64.8 mm according to the maker), holds the 12V rocker |
| Display bracket | Holds the display from behind by its mounting holes, without pressure on the glass |
| Electronics tray | ESP32, converter, sensor boards and terminals; slides out |
| GPS antenna holder | Optional, once its place is known |

## Printing (Bambu Lab A1 mini, at most 180 x 180 x 180 mm)

- **PETG, not PLA:** a camper in the sun gets hot enough to soften PLA.
- Walls 2.4 mm, 0.3 mm clearance around boards, M3 heat-set inserts.
- The border fits on the plate if it stays below 180 mm in both directions.
- No metal or solid infill over the antennas of the boards.
- Keep the inside temperature probe out of this enclosure: the electronics warm it.
- Print a thin outline of the border first and try it in the camper.
- Only fused 12 V wiring in the enclosure, never 230 V.
