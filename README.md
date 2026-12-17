# PicoVGA

Experimentální VGA terminál pro počítač s procesorem **65C02**, postavený
na desce **Waveshare RP2040-Zero**. PicoVGA přijímá příkazy po sběrnici
počítače a vytváří barevný textový obraz pro VGA monitor.

> **Projekt je experimentální.** Časování a elektrická bezpečnost
> obousměrné sběrnice dosud nejsou plně ověřené. Před vlastním zapojením
> si přečtěte [důležitá omezení](docs/PicoVGA-dokumentace.md#stav-a-důležitá-omezení)
> a ověřte napěťové úrovně i časování na svém hardwaru.

## Funkce

- Textová obrazovka **40 × 25 znaků**, VGA přibližně 640 × 480 při 60 Hz.
- Osm přímých barev, samostatná barva textu a pozadí každé buňky.
- ASCII znaky, vlastní grafické znaky, vybrané řídicí kódy podobné PETSCII,
  inverze, kurzor a scrollování.
- Až 16 překryvných spritů 16 × 16 bodů, jednobarevných i vícebarevných,
  a nahrávatelné znakové dlaždice 8 × 8 přes stávající sběrnici 65C02.
- Přímý zápis znakové paměti VRAM a barevné paměti CRAM.
- Osm registrů pro 65C02; na současném hardwaru jsou na `$C0F0–$C0F7`.
- Stavová RGB LED na desce; aktuální implementace jejího blikání zatím
  vyžaduje ověření na hardwaru.

Znaková sada **není ověřená jako plně kompatibilní s PETSCII**. Bitmapový
režim, HDMI a zvuk nejsou zatím implementovány.

## Dokumentace

Podrobný popis registrů, řídicích kódů, barev, zapojení, příkladů a kompletní
mapy grafických znaků je v [dokumentaci PicoVGA](docs/PicoVGA-dokumentace.md).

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
   adresy. Na současném hardwaru je okno `$C0F0–$C0F7`; u jiného
   dekodéru upravte základní adresu v příkladech.
2. Sestavte firmware nebo použijte vlastní ověřený soubor UF2.
3. Připojte RP2040 v režimu BOOTSEL a zkopírujte UF2 na jeho disk.
4. Po restartu by měl VGA monitor zobrazit úvodní text.
5. Zkuste například následující příkazy v BASICu:

```basic
10 POKE $C0F6,7
20 POKE $C0F0,147
30 POKE $C0F0,211
```

Program vymaže obrazovku a vypíše bílé srdce na černém pozadí. Před zadáním
nového programu použijte v BASICu `NEW`.

## Sestavení na Windows

Firmware PicoVGA cílí na desku `waveshare_rp2040_zero`; `busmon` cílí na
`olimex_rp2350_xxl` (RP2350B). Používají Pico SDK 2.3.1, ARM GCC, CMake,
Ninja a Visual Studio C++ Build Tools. SDK musí mít dostupné potřebné
závislosti; projekt `busmon` například používá TinyUSB.

### Pomocí build.bat

Spusťte z kořenového adresáře projektu v PowerShellu:

```powershell
.\build.bat
```

Pro VGA zvolte `2` nebo `V`, pro monitor sběrnice `1` nebo `B`. Busmon se
sestaví pro Olimex PICO2-XXL, VGA pro Waveshare RP2040 Zero. Skript má
nastavené místní cesty `C:\pico-sdk-2.3.1` a
`C:\arm-none-eabi\bin`; pokud používáte jiné, upravte je v
[build.bat](build.bat). CMake a Ninja musí být v `PATH`.

Pro experimentální port VGA na Olimex PICO2-XXL zvolte `4` nebo `P`.
Používá GP32–34 pro R, GP35–37 pro G, GP38–40 pro B, GP41 pro HSYNC a
GP42 pro VSYNC. Původních osm barev se převádí na plnou nebo nulovou úroveň
všech tří bitů příslušného barevného kanálu. RP2350 běží na 252 MHz, nad
specifikací; stabilita přetaktování zatím nebyla ověřena.

Při aktivním `/CS` a vysokém `PHI2` znamená `MEM_R=1` zápis, `MEM_R=0`
čtení. Základní zápis byl ověřen na desce; čtení je experimentální.
Datové GPIO se při vybraném čtení přepínají na výstup. Zapojení předpokládá
převodník 74LVC4245A s `/OE` řízeným `/CS` a `DIR` signálem `MEM_R`.

Před testováním čtení ověřte osciloskopem, že se datové GPIO včas uvolní při
konci `PHI2` a změně směru převodníku; jinak hrozí kolize na sběrnici. Zkuste
nejprve pomalé krokování, teprve poté vyšší frekvence. Když PIO rozpozná
konec fáze před DMA odpovědí, odpověď zahodí; rychlost a stabilita čtení
nejsou ověřené. Výsledek `$C0` při čtení registru na 4 MHz byl hlášen i
po funkčním zápisu; zkrácení čtecí cesty zatím nebylo ověřeno na desce.
Automatický posun adresy při čtení VRAM může selhat při ztraceném nebo rychle
opakovaném čtení. Zpracovávají se pouze A0–A2; A3–A5 nerozšiřují sadu
registrů. Při zahlcení mohou být zápisy ztraceny. Ověřte také 3,3V úrovně.

### Přímo přes CMake

V příkazovém řádku s inicializovaným prostředím Visual Studio C++ Build Tools
upravte následující příklad podle umístění SDK a překladače:

```bat
set "PICO_SDK_PATH=C:\pico-sdk-2.3.1"
cmake -S VGA-2040 -B build-VGA-2040-waveshare_rp2040_zero -G Ninja -DPICO_BOARD=waveshare_rp2040_zero "-DPICO_TOOLCHAIN_PATH=C:\arm-none-eabi\bin"
cmake --build build-VGA-2040-waveshare_rp2040_zero
```

Výstupem je `build-VGA-2040-waveshare_rp2040_zero\pet_vga.uf2`. Firmware se
sestavuje s nastavením `copy_to_ram`.

## Testování

[bus-test.bas](examples/bus-test.bas) zapisuje testovací vzor do 16 buněk VRAM a CRAM
(adresy 248–263) pro vizuální kontrolu. Buňky přepisuje; automatické zpětné
čtení zatím neobsahuje: předchozí varianta s `PEEK` a složenými příkazy
vyvolala v použitém BASICu syntaktické chyby.

Pro záznam měření při zátěži použijte
[protokol osciloskopu a multimetru](docs/HARDWARE_STRESS_TEST_FORM.md).

[stress-test.bas](examples/stress-test.bas) provádí 7 000 zápisů do VRAM, 7 000 zápisů
do CRAM a 120 řádků scrollování; na konci zobrazí sedm barevných srdcí.
Test byl úspěšně spuštěn na prototypu. Jeho dokončení neověřuje zpětným
čtením každý zápis ani neměří rychlost.

Na prototypu proběhly také vizuální a zátěžové testy v assembleru. Přesná
rychlost, dlouhodobá spolehlivost a čtení při zátěži zatím nejsou
prokázány.

[galaxian-test.bas](examples/galaxian-test.bas) je vizuální zátěžový test
nahrávatelného znaku a až 16 vícebarevných spritů na stejných řádcích. Počet
se nastavuje na řádku 5; začíná jedním spritem. Používá
stejnou základní adresu `$C0F0` jako ostatní příklady. Nové
funkce a časová rezerva dosud nebyly ověřeny na skutečné desce; test není
hra ani automatické ověření zápisů. Postup měření je v
[dokumentaci](docs/PicoVGA-dokumentace.md#měření-doby-vykreslení).

Regresní test rendereru a příkazů lze spustit v příkazovém řádku
s inicializovaným prostředím Visual Studio C++ Build Tools:

```bat
cd build-VGA-2040-waveshare_rp2040_zero
cl /nologo /std:c11 /W4 /WX /Fe:graphics_test.exe ..\VGA-2040\tests\graphics_test.c ..\VGA-2040\core\sprites.c ..\VGA-2040\core\video_memory.c ..\VGA-2040\graphics\renderer.c
graphics_test.exe
```

Jde o hostitelský test; neověřuje VGA, PIO, DMA ani časování sběrnice.

## Struktura projektu

| Cesta | Obsah |
|---|---|
| [VGA-2040/](VGA-2040/) | Zdrojový kód VGA firmwaru pro RP2040 a znaková sada |
| [VGA-2350/](VGA-2350/) | Experimentální port pro Olimex PICO2-XXL |
| [VGA-2040/hardware/](VGA-2040/hardware/) | Inicializace desky, sběrnice, VGA a stavové LED |
| [VGA-2040/core/](VGA-2040/core/) | Registry, videopaměť, terminál a sprity |
| [VGA-2040/graphics/](VGA-2040/graphics/) | Sestavení obrazových řádků |
| [VGA-2040/config/](VGA-2040/config/) | Konfigurace desky a parametrů obrazu |
| [VGA-2040/boards/](VGA-2040/boards/) | Konkrétní hardwarové profily |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Přehled modulu a toku dat |
| [docs/HARDWARE_PROFILES.md](docs/HARDWARE_PROFILES.md) | Hardwarové profily a PIO omezení |
| [docs/TECHNICAL_DEBT.md](docs/TECHNICAL_DEBT.md) | Potenciální rizika bez změny firmwaru |
| [busmon/](busmon/) | Samostatný monitor zápisů 65C02 přes USB |
| [PicoVGA-dokumentace.md](docs/PicoVGA-dokumentace.md) | Podrobná dokumentace a mapa znaků |
| [bus-test.bas](examples/bus-test.bas) | BASIC test zápisu a vizuální kontrola VRAM/CRAM |
| [stress-test.bas](examples/stress-test.bas) | BASIC test zápisu a scrollování |
| [bas.bas](examples/bas.bas) | Další BASIC test VGA |
| [build.bat](build.bat) | Interaktivní sestavení VGA nebo monitoru sběrnice |

`busmon` je **jiný firmware**, nikoli funkce spuštěná současně s PicoVGA.
Pro zapojení sběrnice s deskou Olimex PICO2-XXL monitor používá toto mapování
(piny desky jsou uvedeny ve [schématu výrobce](docs/RP2350-PICO2-XXL_Rev_C.pdf)):

| GPIO | Signál busmon |
|---|---|
| GP12 | `/MEM_R` |
| GP13 | `/CS` |
| GP14 | `/RESET` |
| GP15 | `PHI2` |
| GP16–GP23 | D0–D7 |
| GP26–GP31 | A0–A5 |

Monitor vzorkuje všechny cykly po náběžné hraně `PHI2`; režim 1 navíc
vyžaduje aktivní `/CS`, režim 2 zobrazuje všechny cykly. Výpis obsahuje
všechny uvedené signály včetně `/RESET`. Režim `w` sleduje změny při
pomalém krokování a `s` vypíše okamžitý stav. Monitor uvádí stav `MEM_R`;
podle zapojení znamená při aktivním `PHI2` hodnota 1 zápis a 0 čtení.

USB výpis ani pozorování resetu negarantují zachycení všech změn při vysoké
rychlosti; při zahlcení mohou být cykly ztraceny. Časování a zapojení je
nutné ověřit na skutečném hardwaru. Počítadlo ztrát zaznamenává přeplnění
softwarového bufferu, nikoli všechny cykly ztracené v PIO. Před připojením
ověřte, že všechny signály mají bezpečnou úroveň 3,3 V pro GPIO RP2350.

## Známá omezení

- RP2040 běží na **252 MHz**, tedy nad specifikací; stabilita není zaručena.
- Čtení registrů je experimentální; zvláště automatický posun při čtení
  `$C0F3` potřebuje další ověření.
- Bit `READY` je zatím trvale nastavený a není potvrzením přijetí zápisu.
- Maximální bezpečná rychlost sběrnice a rezerva mezi změnou směru převodníku
  a uvolněním datových pinů dosud nebyly změřeny. Nastavení 4 mA na GPIO není
  proudová ochrana proti konfliktu.
- 16 současných spritů, zvláště na stejném řádku, zatím nemá změřenou
  časovou rezervu; počet spritů proto není zárukou plynulých 60 Hz.
- Barevný výstup je přímo omezen na osm barev; skutečné pořadí barev závisí
  na zapojení.

## Licence

Licence projektu zatím není stanovena. Před zveřejněním a volbou licence je
nutné ověřit původ a podmínky použití všech převzatých částí, zejména fontu
a případných obrázků nebo schémat.
