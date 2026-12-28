# The file for the Nextion display (NX8048K050)

The ESP32 draws every page itself. The display only needs a small file with **one empty
page, three fonts and the right speed**. You make it once. Later changes to the pages come
with the normal updates of the ESP32.

You need the [Nextion Editor](https://nextion.tech/nextion-editor/), which only runs on
Windows (a virtual machine should do), and a microSD card of at most 32 GB, formatted as
FAT32. The card is only used for loading.

TODO(survey): these steps come from the maker's documentation and have not been tried yet.
Names in the menus may differ a little.

## Make the file

1. New project. Device: Enhanced, **NX8048K050_011**. Display: horizontal (90 or 270).
   Character encoding: **iso-8859-1**.
2. Tools > Font Generator, three times, in this order. The order gives the fonts their
   numbers.

   | Number | Height | Font | Characters |
   |---|---|---|---|
   | 0 | 24 | Arial, not bold | all of iso-8859-1 |
   | 1 | 32 | Arial, not bold | all of iso-8859-1 |
   | 2 | 40 | Arial, not bold | all of iso-8859-1 |

   Leave the option for a fixed width off. Add each font to the project.
3. Click the empty page 0. Set `sta` to `solid color` and `bco` to `2113` (nearly black).
   Do not put anything on the page.
4. Open `Program.s` in the editor and replace its contents with [Program.s](Program.s).
5. Compile, then File > TFT file output. Copy that one `.tft` file to the card.

## Load it

1. Switch the display off, insert the card, switch it on. It shows the progress.
2. When it reports success: switch off, **remove the card**, switch on.

The screen is black until the ESP32 is connected. Then the pages appear.

## If it does not work

| You see | Probably |
|---|---|
| Black, log says "Display does not answer" | TX and RX swapped, or another speed than 230400 |
| Boxes without text, log says "Display refused commands" | A font is missing |
| Text cut off or wrong size | Fonts in the wrong order or height |
| `?` or wrong sign instead of `°` | Encoding is not iso-8859-1 |

## Good to know

- The clock runs on a CR1220 battery in the holder on the display. Without it the panel
  must get the time from the internet or GPS after each power cut.
- The maker marks this model as "not recommended for new designs". It works, but a
  replacement may be hard to find in some years. The pages are drawn for 800 x 480; any
  other Nextion with that size and a clock should work with a file made the same way.
