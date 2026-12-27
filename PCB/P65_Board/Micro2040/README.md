# PicoVGA V1 – Micro2040 (Waveshare RP2040-Zero)

Nosná karta pro 5V sběrnici P65 s analogovým výstupem VGA.

- Nosná karta: [schéma EAGLE](./carrier.sch), [layout EAGLE](./carrier.brd),
  [náhled schématu](./carrier-schematic.png), [náhled PCB](./carrier-layout-all.png).
- [Výrobní export](./carrier-fabrication.zip): Gerbery, vrtání a podklady pro osazení.
- Modul: [pinout RP2040-Zero](./module-pinout.jpg).

## Procesor a paměť

Na pozici U1 je modul **Waveshare RP2040-Zero** s čipem Raspberry Pi
**RP2040**, dvěma jádry Arm Cortex-M0+ a **264 KiB interní SRAM**. Modul má
**2 MiB QSPI flash** ([profil modulu v Pico SDK][sdk]). Na této kartě není
externí PSRAM ani samostatná videopaměť. USB-C, tlačítka BOOT a RESET
a adresovatelná LED WS2812 na GP16 jsou na modulu, nikoli na nosné kartě.

## Sběrnice a napájení

Mezi hranovým konektorem P65 a 3,3V GPIO je modul
[8BIT_3V3_INTERFACE](../../8Bit_3V3_Interface/8bit_3V3_interface_schematic.png)
v DIL40. Pro data používá obousměrný **74LVC4245A**: směr řídí `/MEM_R`
a výstupy povoluje aktivní `/CS`. Pro adresové a řídicí vstupy používá
74LVC244A. Výběr karty přichází z hostitele jako `/DEV_2`.

| GPIO | Zapojení |
| --- | --- |
| GP0–GP7 | D0–D7, společné piny pro oba směry |
| GP8–GP10 | A0–A2; A3 je přivedena na převodník, ale ne na RP2040 |
| GP11, GP12, GP13 | `/MEM_R`, `/CS` (`/DEV_2`), `/MEM_W` |
| GP29 | `/RESET` ze sběrnice |

`PHI2` není přiveden na RP2040; samostatné signály `/MEM_R` a `/MEM_W`
přicházejí ze sběrnice. Napájení +5 V z P65 jde přímo na 5V stranu
převodníku a přes Schottkyho diodu D1 (1N5819) k modulu. Výstup 3,3 V
modulu napájí nízkonapěťovou stranu převodníku; zem je společná.

## VGA a další rozhraní

Konektor X1 je HD-15: R, G a B jsou na pinech 1, 2 a 3, HSYNC a VSYNC
na pinech 13 a 14. GP26, GP27 a GP28 vedou na R, G a B přes 100 Ω.
Synchronizace jde z GP14 a GP15 přes 200 Ω. Jeden bit na kanál znamená
**RGB111 (3 bity, 8 barev)**. Na kartě není audio, slot SD ani zapojený
výstup IRQ.

## Využití ve firmwaru

[Profil RP2040-Zero](../../../VGA-2350/boards/waveshare_rp2040_zero.h)
(`.\build.bat rp2040-zero`) je sestavený ze stejného zdrojového kódu jako
ostatní desky. Má 256 spritů, palety, šest vrstev a bitmapu 320 × 240;
paletové barvy se zaokrouhlují na 8 barev zapojení. Na osm registrů
(A0–A2) navazuje [okno registrů 8–15](../../../docs/PicoVGA-dokumentace.md#okno-registrů-815).
Zvuk a SD vrací „nepodporováno“, bitmapa 640 × 480 není. Obraz
přibližně 640 × 480 při 60 Hz a text 40 × 25 jsou parametry firmwaru.
Jednotný firmware ještě nebyl ověřen na desce.

[sdk]: https://github.com/raspberrypi/pico-sdk/blob/master/src/boards/include/boards/waveshare_rp2040_zero.h
