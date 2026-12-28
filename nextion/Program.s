// Program.s - start-up code of the Nextion display. Paste it over the contents of
// Program.s in the Nextion Editor. See README.md in this folder.
int sys0=0,sys1=0,sys2=0
// Speed of the serial connection. packages/display.yaml must have the same number.
baud=230400
dim=100
recmod=0
// Tell the ESP32 that the display has started, so that it draws the page again.
printh 00 00 00 ff ff ff
printh 88 ff ff ff
page 0
