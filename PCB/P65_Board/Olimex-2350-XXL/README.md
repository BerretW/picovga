# PicoVGA XXL V2 – Olimex PICO2-XXL

Nosná karta pro 5V sběrnici P65 s VGA a stereofonním výstupem.

- Nosná karta: [schéma EAGLE](./carrier.sch), [layout EAGLE](./carrier.brd).
- Náhledy schématu: [modul a výstupy](./carrier-schematic-module-io.png),
  [převodníky sběrnice](./carrier-schematic-bus-interface.png).
- Náhledy PCB: [obě vrstvy](./carrier-layout-all.png),
  [horní](./carrier-layout-top.png), [dolní](./carrier-layout-bottom.png).
- Modul: [schéma revize C](./module-schematic-rev-c.pdf),
  [pinout konektorů EXT1/EXT2 revize B](./module-pinout-rev-b.bmp).
  Pro revizi C se řiďte jejím schématem; obrázek pinoutu je označený jako revize B.

## Procesor a paměť

MOD1 je **Olimex RP2350-PICO2-XXL** (footprint Rev. C) s čipem
**RP2350B**. Má dvě jádra Arm Cortex-M33 nebo dvě jádra Hazard3 (RISC-V)
a **520 KiB interní SRAM**. Varianta **XXL** má na modulu **16 MiB QSPI
flash**, **8 MiB QSPI PSRAM** (výběr čipu na GP8) a slot microSD.
Slot je zapojený na modulu; ve výchozím režimu SPI1 používá GP9 (CS),
GP10 (SCK), GP11 (MOSI) a GP24 (MISO). Modul nese také USB-C, tlačítka
BOOT a RESET a LED na GP25. Nosná karta nepřidává vlastní paměť ani slot.
Viz [specifikace modulu][olimex] a [schéma modulu revize C](./module-schematic-rev-c.pdf).

## Sběrnice a napájení

V2 má dvě oddělené datové cesty. **74LVC244A** (U1 napájený 3,3 V)
přivádí data z P65 do modulu. **SN74AHCT244** (U5 napájený 5 V) řídí P65
při čtení. Další dva 74LVC244A (U2 a U4) převádějí adresy a řídicí
signály na 3,3 V.

| GPIO | Zapojení podle schématu V2 |
| --- | --- |
| GP0–GP7 | `LV_OUT_D0`–`LV_OUT_D7`, z modulu přes U5 na P65 |
| GP16–GP23 | `LV_IN_D0`–`LV_IN_D7`, z P65 přes U1 do modulu |
| GP26–GP31 | A0–A5 |
| GP12, GP13 | `/MEM_R`, `/CS` (`/DEV_2`) |
| GP14, GP15 | `/MEM_W`, `PHI2` |
| GP43 | `/RESET` ze sběrnice |
| GP47 | `LV_BUS_READY`; R15 (4,7 kΩ) jej drží v nule, pokud jej nic neřídí |

74HCT04 a 74HCT32 povolí výstup U5 (`/OE_READ = 0`) pouze tehdy, když
jsou `/DEV_2` a `/MEM_R` v nule a zároveň `/RESET` a `LV_BUS_READY`
v jedničce. `R/W` se převádí na `LV_RW`, ale není připojen na GPIO.
Vstup +5 V z P65 napájí 5V logiku a přes Schottkyho diodu D2 (SS34)
vstup `VSYS` modulu. 3,3 V pro U1, U2 a U4 dodává modul.

## VGA, audio a IRQ

X1 (HD-15) má R/G/B na pinech 1/2/3 a HSYNC/VSYNC na pinech 13/14.
Každý barevný kanál sčítá tři výstupy přes odpory 2 kΩ, 1 kΩ a 500 Ω
od nejslabšího po nejsilnější bit. To dává **RGB333 (9 bitů, 512
kombinací)**.

| Funkce | GPIO |
| --- | --- |
| R, G, B (od nejslabšího bitu) | GP32–GP34, GP35–GP37, GP38–GP40 |
| HSYNC, VSYNC | GP41, GP42 |
| Audio levé, pravé | GP44, GP46 |
| IRQ6 sběrnice | GP45 přes invertující tranzistor BC547 s pull-upem na 5 V |

Každý audio kanál má RC dolní propust (1 kΩ a 10 nF) a oddělovací
kondenzátor 10 µF před stereofonním jackem X3 (3,5 mm).

## Využití ve firmwaru

[Profil Olimex V2](../../../VGA-2350/boards/olimex_rp2350_xxl.h) sestavíte
příkazem `.\build.bat olimex-v2`. Používá oddělené datové piny, `/MEM_W`
na GP14 a reset na GP43. `BUS_READY` zůstává nízký při inicializaci
a obsluze resetu; firmware jej povolí mimo čtecí impulz. Budič zároveň
blokuje fyzický `/RESET` nezávisle na firmwaru.

Firmware je stejný jako pro PGA2350: 16 registrů (A0–A3), RGB333,
256 spritů, šest vrstev včetně bitmapy 640 × 480, stereo zvuk na GP44/GP46
a microSD slot modulu na SPI1 (GP9 CS, GP10 SCK, GP11 MOSI, GP24 MISO).
PSRAM ani IRQ6 firmware nepoužívá. Výsledky testů staršího prototypu se
nevztahují na V2; nové zapojení ani zvuk a SD ještě nebyly ověřeny na
sestavené kartě.

[olimex]: https://www.olimex.com/Products/RaspberryPi/PICO/RP2350-PICO2-XXL/open-source-hardware
