# PicoVGA Pro – Pimoroni PGA2350

Osazená nosná karta pro 5V sběrnici P65 s VGA a stereofonním výstupem.
Aktuálně je hlavní platformou pro vývoj PicoVGA.

- Nosná karta: [schéma EAGLE](./carrier.sch), [layout EAGLE](./carrier.brd),
  [náhled schématu](./carrier-schematic.png).
- Náhledy PCB: [obě vrstvy](./carrier-layout-all.png),
  [horní](./carrier-layout-top.png), [dolní](./carrier-layout-bottom.png).
- Modul: [schéma Pimoroni PGA2350](./module-schematic.pdf),
  [pinout a rozměry](./module-pinout.pdf).

## Procesor a paměť

U3 je **Pimoroni PGA2350**, modul s průchozími vývody PGA, rozměry
25,4 × 25,4 mm a čipem **RP2350B**. Má dvě jádra Arm Cortex-M33 nebo
dvě jádra Hazard3 (RISC-V) a **520 KiB interní SRAM**.
[Schéma modulu](./module-schematic.pdf)
uvádí **16 MiB QSPI flash** a **8 MiB QSPI PSRAM** (APS6404L). Výběr PSRAM
používá GP47. Jde o paměť modulu, ne o samostatnou VRAM na nosné desce;
způsob využití paměti určuje firmware.

## Sběrnice a napájení

Karta používá stejný modul
[8BIT_3V3_INTERFACE](../../8Bit_3V3_Interface/8bit_3V3_interface_schematic.png)
v DIL40 jako Micro2040: **74LVC4245A** pro obousměrná data,
74LVC244A pro adresy a řízení. Směr dat řídí `/MEM_R` a povolení
převodníku `/CS` ze signálu `/DEV_2`.

| GPIO | Zapojení |
| --- | --- |
| GP0–GP7 | D0–D7, společné piny pro oba směry |
| GP8–GP13 | A0–A5; A4 a A5 přes kanály S1 a S2 převodníku |
| GP14, GP15, GP16 | `/MEM_R`, `/CS` (`/DEV_2`), `/RESET` ze sběrnice |
| GP17 | `PHI2` přes kanál převodníku označený `W`; `/MEM_W` se na modul nevede |
| GP18 | Výstup na IRQ6 přes invertující BC547 s pull-upem na 5 V |

+5 V z P65 je připojeno k `VBUS` modulu a k 5V straně převodníku.
Samostatný **REG1117** z této větve vytváří 3,3 V pro převodník.
Vlastní 3,3V větev PGA2350 je vyvedena na SWD jako `PICO_3V3`; není
spojena s výstupem REG1117.

## VGA, audio a servisní rozhraní

X1 (HD-15) má R/G/B na pinech 1/2/3 a HSYNC/VSYNC na pinech 13/14.
Odporový převodník má tři bity na kanál: **RGB333 (9 bitů, 512
kombinací)**. Na rozdíl od Olimexu V2 je první GPIO každé trojice
připojen přes 500 Ω (nejsilnější bit), druhý přes 1 kΩ a třetí přes
2 kΩ (nejslabší bit).

| Funkce | GPIO nebo zapojení |
| --- | --- |
| R, G, B (od nejsilnějšího bitu) | GP19–GP21, GP22–GP24, GP25–GP27 |
| HSYNC, VSYNC | GP28, GP29 |
| Audio levé, pravé | GP30, GP31; na každý kanál 1 kΩ / 10 nF a vazební kondenzátor 10 µF, výstup na stereofonní jack X3 (3,5 mm) |
| USB | D+/D− z modulu na X2; propojka `USB_POWER` propojuje USB +5 V s +5V větví P65 |
| BOOT, RESET, SWD | BOOT stáhne `BOOTSEL`, RESET stáhne `RUN`; SWD má referenci 3,3 V, SWCLK, GND a SWDIO |
| SPI0 pro SD | GP32 MISO, GP33 CS, GP34 SCK, GP35 MOSI |

Na tomto layoutu jsou signály SPI pojmenované, ale končí na ploškách
U3. Není zde slot SD ani trasy k samostatnému konektoru; použití SD
tedy vyžaduje externí zapojení. S propojkou `USB_POWER` se napájecí
větve USB a P65 přímo spojí, bez oddělení diodou.

## Využití ve firmwaru

[Profil PGA2350](../../../docs/HARDWARE_PROFILES.md#pimoroni-pga2350)
používá A0–A3 pro 16 registrů, RGB333 pro obraz, GP30/GP31 pro stereo
PWM a SPI0 pro SD. Ostatní funkce jsou stejné jako na dalších deskách.
Podpora SD ve firmwaru neznamená, že je slot osazený na této nosné kartě.
