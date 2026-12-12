# PicoVGA

Experimentální VGA terminál pro počítač s procesorem **65C02**, postavený
na desce **Waveshare RP2040-Zero**. PicoVGA přijímá příkazy po sběrnici
počítače a vytváří barevný textový obraz pro VGA monitor.

> **Projekt je experimentální.** Časování a elektrická bezpečnost
> obousměrné sběrnice dosud nejsou plně ověřené. Před vlastním zapojením
> si přečtěte [důležitá omezení](PicoVGA-dokumentace.md#stav-a-důležitá-omezení)
> a ověřte napěťové úrovně i časování na svém hardwaru.

## Funkce

- Textová obrazovka **40 × 25 znaků**, VGA přibližně 640 × 480 při 60 Hz.
- Osm přímých barev, samostatná barva textu a pozadí každé buňky.
- ASCII znaky, vlastní grafické znaky, vybrané řídicí kódy podobné PETSCII,
  inverze, kurzor a scrollování.
- Čtyři překryvné sprity 16 × 16 bodů, jednobarevné i vícebarevné, ovládané
  přes stávající sběrnici 65C02.
- Přímý zápis znakové paměti VRAM a barevné paměti CRAM.
- Osm registrů pro 65C02; příklady předpokládají základní adresu `$CF00`.
- Stavová RGB LED na desce; aktuální implementace jejího blikání zatím
  vyžaduje ověření na hardwaru.

Znaková sada **není ověřená jako plně kompatibilní s PETSCII**. Bitmapový
režim, HDMI a zvuk nejsou zatím implementovány.

## Dokumentace

Podrobný popis registrů, řídicích kódů, barev, zapojení, příkladů a kompletní
mapy grafických znaků je v [dokumentaci PicoVGA](PicoVGA-dokumentace.md).

## Hardware

Použitý prototyp zahrnuje RP2040-Zero, VGA výstup a obousměrný převodník
úrovní 74LVC4245A mezi 5V počítačem a 3,3V RP2040. Přímé připojení 5V
signálů k GPIO RP2040 není bezpečné.

| GPIO | Funkce ve firmwaru PicoVGA |
|---|---|
| GP0–GP7 | D0–D7 přes převodník úrovní |
| GP8–GP10 | A0–A2, výběr registru |
| GP11 | `/MEM_R` (`LV_R`) |
| GP12 | `/CS` |
| GP13 | `/MEM_W` |
| GP14, GP15 | VGA HSYNC, VSYNC |
| GP16 | Vestavěná RGB LED |
| GP26–GP28 | VGA R, G, B podle definice firmwaru |
| GP29 | `/RESET` |

Tato tabulka **nenahrazuje schéma**. Správné směrování a povolení převodníku,
VGA analogový výstup i dekódování adresy závisejí na konkrétním zapojení.
Při testování se také ukázalo možné prohození červeného a modrého kanálu.

## Rychlý začátek

1. Připravte zapojení s odpovídajícími napěťovými úrovněmi a dekodérem
   adresy. Příklady níže používají `$CF00–$CF07`.
2. Sestavte firmware nebo použijte vlastní ověřený soubor UF2.
3. Připojte RP2040 v režimu BOOTSEL a zkopírujte UF2 na jeho disk.
4. Po restartu by měl VGA monitor zobrazit úvodní text.
5. Zkuste například následující příkazy v BASICu:

```basic
10 POKE $CF06,7
20 POKE $CF00,147
30 POKE $CF00,211
```

Program vymaže obrazovku a vypíše bílé srdce na černém pozadí. Před zadáním
nového programu použijte v BASICu `NEW`.

## Sestavení na Windows

Použita byla deska `waveshare_rp2040_zero`, Pico SDK 2.3.1, ARM GCC, CMake,
Ninja a Visual Studio C++ Build Tools. SDK musí mít dostupné potřebné
závislosti; projekt `busmon` například používá TinyUSB.

### Pomocí build.bat

Spusťte z kořenového adresáře projektu v PowerShellu:

```powershell
.\build.bat
```

Zvolte `2` nebo `V` pro VGA, `1` nebo `B` pro monitor sběrnice a `3`
nebo `A` pro USB ACIA. Skript má nastavené místní cesty `C:\pico-sdk-2.3.1` a
`C:\arm-none-eabi\bin`; pokud používáte jiné, upravte je v
[build.bat](build.bat). CMake a Ninja musí být v `PATH`.

### Přímo přes CMake

V příkazovém řádku s inicializovaným prostředím Visual Studio C++ Build Tools
upravte následující příklad podle umístění SDK a překladače:

```bat
set "PICO_SDK_PATH=C:\pico-sdk-2.3.1"
cmake -S VGA -B build-VGA-waveshare_rp2040_zero -G Ninja -DPICO_BOARD=waveshare_rp2040_zero "-DPICO_TOOLCHAIN_PATH=C:\arm-none-eabi\bin"
cmake --build build-VGA-waveshare_rp2040_zero
```

Výstupem je `build-VGA-waveshare_rp2040_zero\pet_vga.uf2`. Firmware se
sestavuje s nastavením `copy_to_ram`.

## USB ACIA (6551)

[ACIA/](ACIA/) je třetí, samostatný firmware pro Waveshare RP2040-Zero.
Po připojení k počítači přes USB se hlásí jako virtuální sériový port
USB CDC (COM). Přenáší obousměrně surové bajty bez převodu konců řádků;
nepoužívá piny TX ani RX. Na PC otevřete příslušný port terminálem nebo
vlastním programem.

Sběrnice používá stejné piny a aktivní úrovně jako VGA: GP0–GP7 D0–D7,
GP8–GP9 A0–A1, GP11 `/MEM_R`, GP12 `/CS`, GP13 `/MEM_W` a GP29 `/RESET`.
GP10 (A2) se nepoužívá. Připojte `/CS` k **aktivně nízkému** výběru
původního R6551; adresní dekodér určuje základní adresu a zrcadlení po
čtyřech registrech. Původní 6551 musí být od sběrnice odpojen, aby nedošlo
ke konfliktu výstupů. Použijte stejný převod úrovní jako u VGA, nikoliv přímé
5V připojení k RP2040. Ověřte také společnou zem a bezpečné napájení při
současném připojení USB a počítače.

| Offset | Čtení | Zápis |
|---|---|---|
| 0 | Přijatý bajt; uvolní přijímací registr | Bajt pro USB |
| 1 | STATUS; čtení smaže příznak IRQ | Programový reset |
| 2 | COMMAND | COMMAND |
| 3 | CONTROL | CONTROL |

STATUS používá bity 7 IRQ, 6 DSR, 5 DCD, 4 TDRE, 3 RDRF a 2 přetečení.
TDRE znamená místo v odesílacím bufferu; před každým zápisem dat vyčkejte,
až je nastaven. RDRF znamená, že je dostupný bajt; po jeho přečtení se
uvolní místo pro další. USB příjem i odesílání mají vlastní buffery po
256 bajtech, navíc k bufferům USB. Pokud program zapíše při nulovém TDRE
a buffer je již plný, bajt se zahodí a nastaví se bit přetečení.
DSR a DCD jsou nulové při otevřeném USB portu s aktivním DTR, jinak jedničkové.

Příklad pro BASIC: `B` nastavte na skutečnou základní adresu původního 6551.
Po otevření USB portu odešle `A` a čeká na jeden přijatý bajt.

```basic
10 B=$D000:REM UPRAVIT ADRESU
20 POKE B+3,$1F:POKE B+2,$0B
30 IF (PEEK(B+1) AND 16)=0 THEN 30
40 POKE B,65
50 IF (PEEK(B+1) AND 8)=0 THEN 50
60 PRINT PEEK(B)
```

### Omezení USB ACIA

- Jde o emulaci registrů a přenosu bajtů, nikoli úplnou náhradu R6551.
  CONTROL a COMMAND lze číst a zapisovat, ale rychlost, délka slova, parita,
  stop bity, echo ani break nemění USB přenos. Původní krystal 1,8432 MHz
  není potřebný; nastavení COM portu na PC rychlost přenosu bajtů neurčuje.
- Bit IRQ indikuje povolený příjem; fyzický výstup IRQ, přerušení vysílače
  a změny modemových signálů nejsou implementovány. Paritní a rámcové chyby
  USB bajtů se nehlásí. Programový reset zachovává CONTROL a horní tři bity
  COMMAND. Hardwarový reset vynuluje COMMAND i CONTROL.
- Pokud USB port není otevřen, data zůstávají v odesílacím bufferu až do
  jeho zaplnění. Odpojení během USB přenosu ani reset nezaručuje doručení
  již předaných bajtů.
- Časování sběrnice, zpětná čtení a USB přenos **dosud nebyly ověřeny na
  hardwaru**. Čtecí PIO vychází z VGA, ale ACIA pořizuje další DMA kopií
  snímek registru; doba odezvy proto není totožná.
  Stejně jako VGA používá firmware přetaktování na 252 MHz a experimentální
  obousměrnou sběrnici; bezpečnost a časové rezervy je nutné změřit před
  použitím.

## Testování

[stress-test.bas](stress-test.bas) provádí 7 000 zápisů do VRAM, 7 000 zápisů
do CRAM a 120 řádků scrollování; na konci zobrazí sedm barevných srdcí.
Test byl úspěšně spuštěn na prototypu. Jeho dokončení neověřuje zpětným
čtením každý zápis ani neměří rychlost.

Na prototypu proběhly také vizuální a zátěžové testy v assembleru. Přesná
rychlost, dlouhodobá spolehlivost a čtení při zátěži zatím nejsou
prokázány.

## Struktura projektu

| Cesta | Obsah |
|---|---|
| [VGA/](VGA/) | Zdrojový kód VGA firmwaru a znaková sada |
| [VGA/hardware/](VGA/hardware/) | Inicializace desky, sběrnice, VGA a stavové LED |
| [VGA/core/](VGA/core/) | Registry, videopaměť, terminál a sprity |
| [VGA/graphics/](VGA/graphics/) | Sestavení obrazových řádků |
| [VGA/config/](VGA/config/) | Konfigurace desky a parametrů obrazu |
| [VGA/boards/](VGA/boards/) | Konkrétní hardwarové profily |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Přehled modulu a toku dat |
| [docs/HARDWARE_PROFILES.md](docs/HARDWARE_PROFILES.md) | Hardwarové profily a PIO omezení |
| [docs/TECHNICAL_DEBT.md](docs/TECHNICAL_DEBT.md) | Potenciální rizika bez změny firmwaru |
| [busmon/](busmon/) | Samostatný monitor zápisů 65C02 přes USB |
| [ACIA/](ACIA/) | Samostatná emulace registrů 6551 a sériový port přes USB |
| [PicoVGA-dokumentace.md](PicoVGA-dokumentace.md) | Podrobná dokumentace a mapa znaků |
| [stress-test.bas](stress-test.bas) | BASIC test zápisu a scrollování |
| [bas.bas](bas.bas) | Další BASIC test VGA |
| [build.bat](build.bat) | Interaktivní sestavení VGA, monitoru nebo USB ACIA |

`busmon` je **jiný firmware**, nikoli funkce spuštěná současně s PicoVGA.
Navíc v něm GP11 znamená A3, zatímco VGA firmware používá GP11 jako
`/MEM_R`. Před použitím monitoru zkontrolujte jeho zapojení a případně
desku přepojte.

## Známá omezení

- RP2040 běží na **252 MHz**, tedy nad specifikací; stabilita není zaručena.
- Čtení registrů je experimentální; zvláště automatický posun při čtení
  `$CF03` potřebuje další ověření.
- Bit `READY` je zatím trvale nastavený a není potvrzením přijetí zápisu.
- Maximální bezpečná rychlost sběrnice a rezerva mezi změnou směru převodníku
  a uvolněním datových pinů dosud nebyly změřeny. Nastavení 4 mA na GPIO není
  proudová ochrana proti konfliktu.
- Barevný výstup je přímo omezen na osm barev; skutečné pořadí barev závisí
  na zapojení.

## Licence

Licence projektu zatím není stanovena. Před zveřejněním a volbou licence je
nutné ověřit původ a podmínky použití všech převzatých částí, zejména fontu
a případných obrázků nebo schémat.
