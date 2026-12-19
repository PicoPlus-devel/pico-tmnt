# pico-tmnt

**v0.2** adds support for the Adafruit Fruit Jam Touch Deck and a *Button Layout* setting, extends the volume setting to more boards, and lets USB controllers recover by themselves when they briefly stop responding.

An emulator of the arcade games Teenage Mutant Ninja Turtles and M.I.A. - Missing in Action (Konami, 1989) for RP2350 boards with HDMI output. Besides HDMI, LCD screens are supported, starting with the Fruit Jam Touch Deck.

# General Info

[Binaries for each configuration are at the end of this page](#downloads___).

[See the readme for the supported boards, the game data and the controls](https://github.com/PicoPlus-devel/pico-tmnt#readme)

> [!IMPORTANT]
> An **RP2350** board with HSTX video output is required: the Adafruit Fruit Jam, a Pimoroni Pico Plus 2 or Raspberry Pi Pico 2, the Murmulator M2, the Adafruit Feather RP2350 with HSTX port, the Olimex RP2040-PICO-PC with a Pico Plus 2 or Pico 2, the Pico Computer 3 or the PCB for the Waveshare RP2350-PiZero. PSRAM is optional: without it, the games run from the board's flash, and TMNT needs 8 MB of flash. The original RP2040 (Pico 1) is not supported.

# Changelog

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

<a name="downloads___"></a>
## Downloads by configuration

The ROM set installer for Windows: [updateAll.exe](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/updateAll.exe)

Binaries for each configuration are listed below. Only RP2350-based boards with HSTX video output are supported.

Wiring and assembly are the same as for the NES emulator; see the [pico-infonesPlus documentation](https://github.com/PicoPlus-devel/pico-infonesPlus#setup) for the RP2350 boards listed below.

### Standalone boards

| Board | Binary |
|:--|:--|
| Adafruit Fruit Jam | [picoTMNT_AdafruitFruitJam_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_AdafruitFruitJam_arm_piousb.uf2) |
| Adafruit Fruit Jam with the Fruit Jam Touch Deck | [picoTMNT_AdafruitFruitJamTouchDeck_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_AdafruitFruitJamTouchDeck_arm_piousb.uf2) |
| Adafruit Feather RP2350 with TLV320DAC3100 | [picoTMNT_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_AdafruitFeatherRP2350_TLV320DAC3100_arm_piousb.uf2) |

### Breadboard

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoTMNT_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_AdafruitDVISD_pico2_arm.uf2) |

### PicoNES PCB (PCB required)

| Board | Binary |
|:--|:--|
| Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoTMNT_AdafruitDVISD_pico2_arm.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_AdafruitDVISD_pico2_arm.uf2) |

PCB: [pico_nesPCB_v2.6.zip](https://github.com/PicoPlus-devel/pico-infonesPlus/releases/latest/download/pico_nesPCB_v2.6.zip). [Readme](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-raspberry-pi-pico-or-pico-2-and-pimoroni-pico-plus-2)

3D-printed case: [thingiverse.com/thing:6689537](https://www.thingiverse.com/thing:6689537). When the board is fitted on male headers, use the latest top cover; the older covers assume a Pico soldered flat and leave no room for the USB cable.

### Murmulator M2

| Board | Binary |
|:--|:--|
| Murmulator M2 | [picoTMNT_MurmulatorM2_arm.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_MurmulatorM2_arm.uf2) |

### Olimex RP2040-PICO-PC

| Board | Binary |
|:--|:--|
| Olimex RP2040-PICO-PC with a Pimoroni Pico Plus 2 or Raspberry Pi Pico 2 | [picoTMNT_OlimexPicoPC_arm.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_OlimexPicoPC_arm.uf2) |

### Pico Computer 3

For more info about the Pico Computer 3 see https://github.com/UKTailwind/Pico-Computer-3

| Board | Binary |
|:--|:--|
| Pico Computer 3 (PC3) | [picoTMNT_PicoComputer3_arm.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_PicoComputer3_arm.uf2) |

### PCB Waveshare RP2350-PiZero

For more info about this PCB, designed by Liu Szuping, see [PCB with Waveshare RP2350-PiZero](https://github.com/PicoPlus-devel/pico-infonesPlus#pcb-with-waveshare-rp2350-pizero). The PCB design is not yet available.

| Board | Binary |
|:--|:--|
| Waveshare RP2350-PiZero (*) | [picoTMNT_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2](https://github.com/PicoPlus-devel/pico-tmnt/releases/latest/download/picoTMNT_WaveShareRP2350PiZeroLiuPCB_arm_piousb.uf2) |

This binary is only for the RP2350-PiZero on this PCB.

(*) If you fitted this board with PSRAM and it has a non-Winbond flash chip, apply the [flash_config fix](https://github.com/PicoPlus-devel/pico-infonesPlus#psram-with-a-non-winbond-flash-chip) before flashing the emulator.
