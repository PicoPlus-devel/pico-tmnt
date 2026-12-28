# History of changes

## v0.2

- **Adafruit Fruit Jam Touch Deck.** The games now run on an Adafruit Fruit Jam with the [Fruit Jam Touch Deck 2.8"](https://www.adafruit.com/product/6562) display instead of a monitor, with sound from the speaker or the headphone jack of the Fruit Jam. See [Fruit Jam Touch Deck](https://github.com/PicoPlus-devel/pico-tmnt#fruit-jam-touch-deck) in the readme.
- **USB controllers.** A USB controller that briefly stopped responding stayed unresponsive until it was plugged in again. It now recovers by itself.
- **Button layout.** A NES controller now attacks with B and jumps with A. Controllers with four face buttons follow the new *Button Layout* setting, as in pico-infonesPlus. NES, the default, attacks with the bottom button and jumps with the right one. SNES attacks with Y, jumps with B and uses A for the third button (M.I.A.: knife, jump and weapon). Rapid fire follows the attack button and is now called *Rapid Fire on B*.
- **Volume.** *Fruit Jam Volume Control* in the settings menu is now called *Volume* and also sets the level of the Feather RP2350 with the TLV320DAC3100 and the audio jack of the Olimex RP2040-PICO-PC. A short tune plays while it is selected, so you can hear the level.
- **Game list.** The game played last no longer starts by itself after ten seconds: the list waits until you choose a game.

## v0.1

- First release: *Teenage Mutant Ninja Turtles* and *M.I.A. - Missing in Action*, from MAME's ROM sets, with sound, including the title theme and the voices of TMNT.
- The four-player and two-player versions of TMNT play, with two controllers.
- With both games on the SD card, a carousel at start-up shows them, with the title screen of each game. In pico-bootLoader's attract mode it moves to the game that is about to start.
- The DIP switches can be changed in the settings menu. Saving a change restarts the game.
- Boards without PSRAM, such as the Raspberry Pi Pico 2, run the games from flash. The first time a game starts, its data is copied into the board's flash, with a progress screen, and the board restarts into the game. Later starts take a fraction of a second. The flash holds one game at a time.
- A game that needs more flash than the board has is not offered. On a Raspberry Pi Pico 2 (4 MB of flash) this is TMNT. See [Boards without PSRAM](https://github.com/PicoPlus-devel/pico-tmnt#boards-without-psram) in the readme.
- The games also run from [pico-bootLoader](https://github.com/PicoPlus-devel/pico-bootLoader), including its attract mode.
