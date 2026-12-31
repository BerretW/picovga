# PicoVGA

[![PicoVGA CI](https://github.com/BerretW/picovga/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/BerretW/picovga/actions/workflows/ci.yml)

**Grafický, zvukový a úložný koprocesor pro Project65 a další počítače s 65C02.**

PicoVGA přijímá příkazy a data z osmibitové sběrnice. Samostatně generuje VGA
obraz, vykresluje text, bitmapy, dlaždice a sprity; na deskách s RP2350
přidává stereo syntezátor a přístup k SD kartě. Hostitelský procesor nemusí
generovat obraz ani zvuk v reálném čase.

## Rychlé odkazy

- [Ověřený firmware PGA2350 A5 (UF2)](firmware/pga2350-a5-stable/pet_vga.uf2)
- [Dokumentace API a registrů](docs/PicoVGA-dokumentace.md)
- [Nativní 80sloupcový textový režim (RP2350)](docs/TEXT80.md)
- [BASIC příklady](examples/)
- [Hardwarové profily a zapojení](docs/HARDWARE_PROFILES.md)
- [Výrobní podklady PCB](PCB/)
- [Interaktivní kusovníky a osazovací plány (iBOM)](IBOM.md)
- [Automatická sestavení a testy](https://github.com/BerretW/picovga/actions)

## Podporovaný hardware

**Pimoroni PGA2350 je aktuálně hlavní vývojová platforma.** Všechny tři desky
sestavujete ze **stejného zdrojového kódu** ([VGA-2350](VGA-2350/)) a mají
stejné příkazové rozhraní. Liší se zapojením, barevnou hloubkou a tím, co je
na desce fyzicky osazené.

| Vlastnost | [Waveshare RP2040-Zero](PCB/P65_Board/Micro2040/README.md) | [Olimex PICO2-XXL V2](PCB/P65_Board/Olimex-2350-XXL/README.md) | [Pimoroni PGA2350](PCB/P65_Board/PGA2350/README.md) |
|---|---|---|---|
| VGA signál / text | ~640 × 480 / 60 Hz, 40 × 25 | 40 × 25 nebo 80 × 25 | 40 × 25 nebo 80 × 25 |
| Barvy na výstupu | 8 (RGB111) | 512 (RGB333) | 512 (RGB333) |
| Sprity 16 × 16 | ID 0–255 | ID 0–255 | ID 0–255 |
| Palety, transformace a kolize spritů | ano | ano | ano |
| Palety textu a spritů 16 × 16 | ano (zaokrouhlené na 8 barev) | ano | ano |
| Šest vrstev, 2 tilemapy 64 × 64 | ano | ano | ano |
| Bitmapa | 320 × 240, 8 barev | 320 × 240 RGB333 i 640 × 480 RGB332 | 320 × 240 RGB333 i 640 × 480 RGB332 |
| Stereo zvuk (6 hlasů) | ne – chybí výstup | GP44/GP46 | GP30/GP31 |
| SD karta (RAW, FAT16/FAT32) | ne – chybí slot | microSD, SPI1 | SPI0 |
| Registry | 8 přímo, 8–15 přes [okno](docs/PicoVGA-dokumentace.md#okno-registrů-815) | 16 přímo | 16 přímo |
| Ověřeno na desce | jednotný firmware zatím ne | zatím ne | A5 ano, A6 zatím ne |

Na RP2040-Zero vrací zvukové a SD příkazy stav „nepodporováno“, program
tedy neuvízne. Hires (640 × 480) se na něj nevejde do paměti a příkaz ho
odmítne jako neplatný.

Počet ID spritů není zárukou vykreslení všech překryvů na stejném řádku
při 60 Hz. Před změnou ukládání spritů bylo v terminálovém režimu změřeno
26 spritů na stejných řádcích na RP2040-Zero a 38 na PGA2350; po změně
nebyly limity znovu změřeny. HDMI není
implementováno. Znaková sada není ověřená jako plně kompatibilní s PETSCII.

## Grafický engine

Na všech deskách lze nezávisle povolit šest vrstev v pevném pořadí:

| Vrstva | Obsah |
|---|---|
| L5 | Textový overlay/HUD, 40 × 25 znaků |
| L4 | Sprity ID 128–255 |
| L3 | Sprity ID 0–127 |
| L2 | BG1: tilemapa s nezávislým posunem |
| L1 | BG0: tilemapa s nezávislým posunem |
| L0 | Bitmapa RGB333 nebo RGB332 (na RP2040 jen 320 × 240 v 8 barvách) |

Tilemapy používají 1024 společných dlaždic 8 × 8. Vyšší vrstvy mají logické
rozlišení 320 × 240 i při 640 × 480 bitmapě. Každý sprite může vybrat vlastní
paletu; text sdílí jednu paletu, jednotlivé buňky mají vlastní indexy popředí
a pozadí. Podporovány jsou nahrávatelné grafické znaky, kurzor, scrollování,
inverze a přímý přístup k VRAM/CRAM.

Po resetu se spustí původní terminálový režim; vrstvy se zapínají explicitně.
Podrobnosti: [bitmapa a vrstvy](docs/PicoVGA-dokumentace.md#bitmapa-a-šest-vrstev).

## Audio a SD (API A5 a A6)

Platí pro PGA2350 a Olimex V2 (na Olimexu zatím neověřeno na desce).

- Stereo PWM výstup (PGA2350 GP30/GP31, Olimex GP44/GP46), šest hlasů
  s tónem, šumem, obálkami a nezávislou hlasitostí pro levý/pravý kanál.
- SD karta (PGA2350 SPI0, Olimex microSD na SPI1): sektorové operace
  i soubory FAT16/FAT32, čtení, zápis a výpis adresáře. Karta není nutná
  pro start ani zvuk.
- [Audio demo](examples/pga2350-audio.bas) · [SD demo](examples/pga2350-sd.bas)
  · [SD API](docs/PGA2350-SD.md)

## Stabilní firmware a stav vývoje

**PGA2350 API A5 ($A5, 165):** [pet_vga.uf2](firmware/pga2350-a5-stable/pet_vga.uf2)
je přesná kopie sestavení, u kterého autor potvrdil funkční vrstvy, zvuk a SD
na prototypu. Metadatové označení `A5-dev` zůstalo zachováno, protože binárka
nebyla přestavěna. Starší
[ověřené A4](https://raw.githubusercontent.com/BerretW/picovga/pga2350-a4-stable/firmware/pga2350-a4-stable/pet_vga.uf2)
je stále dostupné. Nové artefakty CI jsou vývojová sestavení, nikoli náhrada
ověřených binárek.

**Vývojový firmware API A6 ($A6, 166):** jednotný firmware pro všechny tři
desky. Obsahuje [změnu velikosti a zrcadlení spritů](docs/PicoVGA-dokumentace.md#velikost-a-zrcadlení-spritů)
a [dotaz na kolizi dvou spritů](docs/PicoVGA-dokumentace.md#dotaz-na-kolizi-spritů).
Kolize nastane jen při překrytí neprůhledných pixelů obou spritů, nikoli při
pouhém překrytí jejich obdélníků. Jednotná verze A6 zatím nebyla ověřena na
žádné desce; stabilní A5 pro PGA2350 zůstává beze změny.

Oproti dřívějším profilům RP2040-Zero a Olimex se mění formát barev: atribut
textu je `BBBBFFFF`, hodnoty 1–15 ve vícebarevném spritu jsou přímé indexy
palety a příznak inverze je bit 1 (dříve bit 3). Starší programy pro tyto
desky je nutné upravit.

Výchozí báze registrů je `BA=49392` ($C0F0); PGA2350 a Olimex V2 používají
$C0F0–$C0FF, RP2040-Zero jen $C0F0–$C0F7.
Verzi lze na deskách se 16 registry ověřit pomocí `PRINT PEEK(BA+15)`:
A5 vrací 165, A6 i sestavení `A7-1024Tiles` vrací 166. Rozšíření atlasu zachovává
API kompatibilitu; kapacitu lze ověřit [BASIC testem](examples/tile-atlas-test.bas)
(SEEK na bajt 32767 cíle 3 musí uspět). Na RP2040-Zero použijte
[okno registrů](docs/PicoVGA-dokumentace.md#okno-registrů-815).
Adresa závisí na externím dekodéru.

> **Hardware je experimentální.** Časování a elektrická bezpečnost
> obousměrné sběrnice dosud nejsou plně ověřené. Před zapojením zkontrolujte
> napěťové úrovně, směr převodníku a časování. Běžný firmware běží na 252 MHz
> (nad specifikací). Ani funkční prototyp, ani CI negarantují dlouhodobou
> spolehlivost nebo provoz při všech kombinacích zátěže.
> Viz [omezení](docs/PicoVGA-dokumentace.md#stav-a-důležitá-omezení).

## Dokumentace

Podrobný popis registrů, řídicích kódů, barev, zapojení, příkladů a kompletní
mapy grafických znaků je v [dokumentaci PicoVGA](docs/PicoVGA-dokumentace.md).
Pro implementaci ovladače 65C02 použijte [mapu registrů](docs/PicoVGA-dokumentace.md#adresování)
a [bajtové formáty příkazů pro sprity a znaky](docs/PicoVGA-dokumentace.md#sprity).
Pro barevný text viz [paletové API](docs/PicoVGA-dokumentace.md#textové-palety)
a [vizuální test v BASICu](examples/pga2350-palettes.bas).

## Hardware

### Původní varianta RP2040-Zero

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
   adresy. Příklady předpokládají bázi `$C0F0` (8 registrů na RP2040-Zero,
   16 na Olimex V2 a PGA2350); u jiného dekodéru upravte adresu v příkladech.
2. Sestavte firmware nebo použijte vlastní ověřený soubor UF2.
3. Připojte desku v režimu BOOTSEL a zkopírujte UF2 na její disk.
4. Po restartu by měl VGA monitor zobrazit úvodní text.
5. Zkuste například následující příkazy v BASICu:

```basic
10 POKE $C0F6,7
20 POKE $C0F0,147
30 POKE $C0F0,211
```

Program vymaže obrazovku a vypíše bílé srdce na černém pozadí. Před zadáním
nového programu použijte v BASICu `NEW`.

## Sestavení firmwaru

### Windows

Firmware PicoVGA má varianty pro `waveshare_rp2040_zero`, `olimex_rp2350_xxl` a `pimoroni_pga2350`;
`busmon` se standardně sestavuje pro Olimex. Používají Pico SDK 2.3.1, ARM GCC, CMake,
Ninja a Visual Studio C++ Build Tools. SDK musí mít dostupné potřebné
závislosti; projekt `busmon` například používá TinyUSB.

#### Pomocí build.bat

Spusťte z kořenového adresáře projektu v PowerShellu:

```powershell
.\build.bat
```

Pro VGA na Waveshare zvolte `2` nebo `V`, pro monitor sběrnice `1` nebo `B`. Skript má
nastavené místní cesty `C:\pico-sdk-2.3.1` a
`C:\arm-none-eabi\bin`; pokud používáte jiné, upravte je v
[build.bat](build.bat). CMake a Ninja musí být v `PATH`.

Bez nabídky lze sestavit konkrétní desku nebo všechny tři aktuální VGA profily:

```powershell
.\build.bat rp2040-zero
.\build.bat pga2350
.\build.bat olimex-v2
.\build.bat all
```

| Profil | Soubor k nahrání přes BOOTSEL |
| --- | --- |
| `rp2040-zero` | `build-VGA-2350-waveshare_rp2040_zero\picovga-rp2040-zero.uf2` |
| `pga2350` | `build-VGA-2350-pimoroni_pga2350\picovga-pga2350.uf2` |
| `olimex-v2` | `build-VGA-2350-olimex_rp2350_xxl\picovga-olimex-v2.uf2` |

Skript pojmenované kopie ukládá vedle původního `pet_vga.uf2`. Režim `all`
(v nabídce `6`) sestavuje jen VGA a zastaví se při první chybě.
**`olimex-v2` je pro [Olimex V2](PCB/P65_Board/Olimex-2350-XXL/README.md), ne pro starší prototyp.**

Pro **Pimoroni PGA2350** podle [schématu nosné desky](PCB/P65_Board/PGA2350/carrier-schematic.png)
zvolte `5`, `G` nebo argument `pga2350`. Mapu GPIO a postup ověření najdete
v [hardwarových profilech](docs/HARDWARE_PROFILES.md#pimoroni-pga2350).

Stejná volba sestaví také **`pga2350_av_test.uf2`** pro samostatný test
bez počítače 65C02. Nahoře jsou čtyři stupnice: červená, zelená, modrá a šedá,
každá s osmi stupni od černé po maximum. Dole je všech 512 kombinací RGB:
osm bloků 8 × 8, v každém přibývá červená doprava a zelená dolů. Modrá
přibývá mezi bloky zleva doprava, pak ve druhé řadě. Na stereovýstupu se opakuje 1 s tónu
500 Hz vlevo (GP30), 0,25 s ticha, 1 s tónu 1 kHz vpravo (GP31)
a 0,75 s ticha. Začněte s nízkou hlasitostí na zesilovači.
Test běží na 126 MHz a neinicializuje sběrnici ani IRQ.

Pro **Olimex PICO2-XXL V2** zvolte `4`, `P` nebo argument `olimex-v2`.
Firmware čte data na GP16–GP23, odpovídá na GP0–GP7 a povoluje
výstupní budič přes `BUS_READY` na GP47. Reset je na GP43. Profil má
16 registrů, RGB333, stereo zvuk na GP44/GP46 a microSD na SPI1.
Tento profil je sestavený pro V2, ale ještě nebyl ověřen na osazené kartě.

<details>
<summary>Olimex PICO2-XXL – archiv diagnostiky staršího prototypu (nikoli V2)</summary>

Následující zapojení a výsledky měření platí pro starší prototyp
s obousměrným převodníkem, ne pro aktuální profil V2.

Při aktivním `/CS` a vysokém `PHI2` znamená `MEM_R=1` zápis, `MEM_R=0`
čtení. Na prototypu Olimex PICO2-XXL byl potvrzen základní zápis i zpětné čtení
registrů z 65C02. Maximální rychlost ani spolehlivost při zátěži tím ověřeny nejsou.
Datové GPIO se při vybraném čtení přepínají na výstup. Zapojení předpokládá
převodník 74LVC4245A s `/OE` řízeným `/CS` a `DIR` signálem `MEM_R`.
GAL obsahuje `PIN 18 = !MEMR` a rovnici `MEMR = PHI2 & RW`. Fyzický
výstup, připojený na GP12, je tedy invertovaný: `MEM_R = !(PHI2 & RW)`.
Při `PHI2=0` je 1, při čtení během `PHI2=1` je 0. `/CS` je odvozeno
pouze z adresy. Běžné čtecí PIO používá impulz `MEM_R` přímo. Pokud při
prvním vzorku ještě není aktivní `/CS`, opakuje vzorkování během téhož
impulzu. Adresu bere ze vzorku, ve kterém jsou aktivní oba signály.
Zápisové PIO nadále používá `PHI2`.

Pro diagnostiku lze sestavit `PICOVGA_IGNORE_BUS_RESET=ON`: vstup `/RESET`
se pak ignoruje i při dekódování zápisů. Na obrazovce je `BUS RESET IGNORED`.
Jde o dočasný testovací režim, nikoliv vypnutí resetu samotného RP2350.
Při testu na desce s tímto režimem zápis 5 do `$C0F6` a následné čtení
vrátily 5 bez pozorovaného restartu. Příčina předchozího restartu zatím
není potvrzena; funkce externího resetu nebyla samostatně otestována.

Před testováním čtení ověřte osciloskopem, že se datové GPIO včas uvolní při
konci `PHI2` a změně směru převodníku; jinak hrozí kolize na sběrnici. Zkuste
nejprve pomalé krokování, teprve poté vyšší frekvence. Na 4 MHz diagnostika
prokázala, že pevná odpověď 5 došla procesoru, ale čtení přes DMA vracelo
192. Současná experimentální verze používá místo DMA čtyři přímo adresovatelné
registry RX FIFO PIO, v každém dvě hodnoty. Firmware je aktualizuje při změně
registrů; PIO z nich čte po aktivaci `MEM_R`. Základní čtení hodnoty 5 bylo
ověřeno s ignorovaným externím resetem. Verze vyžaduje stabilní adresu a `/CS`
při vzorkování; její časování a další hodnoty zatím ověřeny nejsou.
Volba CMake `PICOVGA_READ_DIAGNOSTIC=ON` sestaví pouze diagnostický firmware:
bez DMA vrací při každém vybraném čtení pevnou hodnotu 5 místo registru.
Zápis zůstává zachován, čtení registrů a posun VRAM v tomto režimu nefungují.
Na posledním řádku `SAMP` indikuje čtení rozpoznané přibližně 20 ns po PHI2,
`OUT` povolení výstupu a `LATE` pozdější zachycení vybraného čtení
zápisovým PIO automatem. Indikace jsou trvalé do restartu.

Při testu na PICO2-XXL a procesoru 4 MHz vrátil `PEEK($C0F6)` hodnotu
192. První diagnostický firmware kontroloval `MEM_R` a `/CS` ihned po
náběhu PHI2: zobrazil `EARLY=0 OUT=0 LATE=1` a také vrátil 192. Po
odložení kontroly přibližně o 40 ns zobrazil `SAMP=1 OUT=1 LATE=1` a
vrátil pevnou diagnostickou hodnotu 5. To ukazuje, že dřívější kontrola
čtení nerozpoznala; samotný test neurčuje, který ze signálů se ustálil
později.

Předchozí DMA cesta kontrolovala řízení po začátku PHI2; později byla
upravena na spouštění impulzem `MEM_R`. Obě varianty na desce vracely 192.

První DMA diagnostika ukázala `DMA=0 REG6=0 ERR=0 LATE=1 C=05`.
Rozšířená diagnostika ukázala `SEL=1 A=1 D=1 R6=1 ERR=0 L=1 C=05`:
DMA tedy dokončila přenos ze správného registru bez hlášené chyby.
Následně `OUT=1 A=1 D=1 R6=1 ERR=0 L=1 C=05` potvrdilo i provedení
PIO instrukce povolující výstup; čas příchodu dat k procesoru není známý.
Diagnostika `/MEMR` cesty nejprve ukázala `OUT=1 A=1 D=1 R6=0 ERR=0 L=1 C=05`.
Upřesněná diagnostika pak ukázala `I=6 B=1`: DMA četla správný registr;
předchozí ukazatel `R6` nezaznamenal každý přenos spolehlivě.
Volba `PICOVGA_DMA_DIAGNOSTIC=ON` nyní sestaví variantu s ukazateli na
posledním řádku: povolení datových výstupů (`OUT`), dokončení adresového (`A`) a datového
(`D`) DMA kanálu, index poslední DMA adresy (`I`), shoda základu tabulky (`B`), chyba DMA (`ERR`),
pozdější záchyt čtení (`L`) a hodnota registru barvy v hex (`C`). `I`, `B`
a `C` zobrazují poslední zachycenou hodnotu; ostatní ukazatele zůstávají do
restartu. Diagnostický příznak `OUT` se nastavuje
bezprostředně po povolení výstupu, samotnou odpověď tedy nezdržuje.

Automatický posun adresy při čtení VRAM může selhat při ztraceném nebo rychle
opakovaném čtení. RP2040-Zero používá A0–A2; Olimex V2 a PGA2350 A0–A3
pro 16 registrů (starší Olimex prototyp z těchto měření jen A0–A2). Při
zahlcení mohou být zápisy ztraceny. Ověřte také 3,3V úrovně.

</details>

### Přímo přes CMake

V příkazovém řádku s inicializovaným prostředím Visual Studio C++ Build Tools
upravte následující příklad podle umístění SDK a překladače:

```bat
set "PICO_SDK_PATH=C:\pico-sdk-2.3.1"
cmake -S VGA-2350 -B build-VGA-2350-waveshare_rp2040_zero -G Ninja -DPICO_BOARD=waveshare_rp2040_zero "-DPICO_TOOLCHAIN_PATH=C:\arm-none-eabi\bin"
cmake --build build-VGA-2350-waveshare_rp2040_zero
```

Výstupem je `build-VGA-2350-waveshare_rp2040_zero\pet_vga.uf2`. Firmware se
sestavuje s nastavením `copy_to_ram`.

### Linux / CMake

Připravte ARM GCC, CMake, Ninja, Python 3 a Pico SDK 2.3.1 včetně
rekurzivních submodulů (PGA2350 potřebuje FatFs ze SDK; busmon TinyUSB).
Nastavte proměnnou `PICO_SDK_PATH` na absolutní cestu ke SDK.

```bash
export PICO_SDK_PATH=/cesta/k/pico-sdk
cmake -S VGA-2350 -B build-pga2350 -G Ninja -DPICO_BOARD=pimoroni_pga2350 -DCMAKE_BUILD_TYPE=Release
cmake --build build-pga2350 --parallel
```

| Zdroj pro `cmake -S` | `PICO_BOARD` | Výstup |
|---|---|---|
| VGA-2350 | waveshare_rp2040_zero | pet_vga.uf2 |
| VGA-2350 | olimex_rp2350_xxl | pet_vga.uf2 |
| VGA-2350 | pimoroni_pga2350 | pet_vga.uf2, pga2350_av_test.uf2 |
| busmon | olimex_rp2350_xxl | bus_monitor.uf2 |

Pro každou kombinaci používejte vlastní adresář sestavení (`-B`).

## CI a automatické testy

[GitHub Actions](https://github.com/BerretW/picovga/actions/workflows/ci.yml)
při pushi, pull requestu nebo ručním spuštění:

- sestavuje všechny čtyři profily z výše uvedené tabulky;
- ukládá samostatné UF2 a ELF artefakty každého profilu (včetně AV testu PGA2350);
- spouští nativní C testy rendereru, spritů, palet, portů, syntézy,
  SD SPI a busmonu s AddressSanitizerem a UndefinedBehaviorSanitizerem;
- spouští Python modely PIO čtení a scanoutu vrstev;
- samostatně sestavuje a testuje FatFs s emulovanou SD kartou.

Nativní testy lze spustit na Linuxu bez Pico SDK (GCC a Python 3):

```bash
bash scripts/test-host.sh
```

Testy úložiště vyžadují Pico SDK 2.3.1 včetně submodulů:

```bash
cmake -S VGA-2350/tests/storage -B build-storage-host -G Ninja -DPICO_SDK_PATH="$PICO_SDK_PATH" -DCMAKE_BUILD_TYPE=Debug
cmake --build build-storage-host
ctest --test-dir build-storage-host --output-on-failure --no-tests=error
```

CI neověřuje fyzický VGA signál, skutečné časování sběrnice, analogový zvuk
ani dlouhodobý provoz SD nebo přetaktování. Proto zachováváme ověřené UF2
a zvláštní [testovací protokol pro skutečný hardware](docs/HARDWARE_STRESS_TEST_FORM.md).

## Testování na hardwaru

**Olimex PICO2-XXL:** s běžným firmwarem (bez diagnostických režimů)
zadejte v BASICu `NEW`, vložte [vga2350-rw.bas](examples/vga2350-rw.bas) a spusťte
`RUN`. Test zapíše a přečte hodnoty 85 a 170 v registru barvy `$C0F6` a vrátí
původní barvu. Pak přepíše buňky 248–263 ve VRAM (znaky A–P) i CRAM
(atributy 16–31). Obě paměti přečte postupně přes `$C0F3`, takže kontroluje
i automatický posun adresy přes hranici 255/256. Úspěch oznámí
`PASS: COLOR, VRAM, CRAM`; při první neshodě vypíše `FAIL`, očekávanou
a přečtenou hodnotu a u paměti také číslo buňky, počáteční a následný stav
adresních registrů (dolní a horní bajt včetně volby banky) a hodnotu `$C0F7`.
Při prvním testu na prototypu prošel registr barvy, ale hned první čtení
VRAM na adrese 248 vrátilo 5 místo 65. K ověření CRAM se test nedostal.
Test používá desetinné
adresy a vyžaduje `PEEK` i `POKE`.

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
stejnou základní adresu `$C0F0` jako ostatní příklady.
časová rezerva tohoto testu není prokázána; test není hra ani automatické
ověření zápisů. Postup měření je v
[dokumentaci](docs/PicoVGA-dokumentace.md#měření-doby-vykreslení).

**Test maximálního počtu spritů:** všechny tři profily podporují ID 0–255.
Výběr palety spritu ověří [vizuální test](examples/pga2350-sprite-palettes.bas).

Po nahrání firmwaru spusťte [sprites256.bas](examples/sprites256.bas)
se správnou bází `BA` na řádku 10. `MX=256` na řádku 15 otestuje všechna ID.
Program nahraje sprity do mřížky s 18 sloupci a všechny
posune o osm bodů doprava.
Při 36 a 37 spritech se nahrávání zastaví pro kontrolu začátku třetí řady;
`1` pokračuje, `0` nechá obraz na monitoru. Začněte po resetu, aby v mřížce
nezůstaly sprity z minulého běhu.
Volbou `1` po posunu celé mřížky přejdete na test zátěže:
začne se 16 sprity na stejných obrazových řádcích a další počet zadáváte ručně.
Pozice se po 18 spritech opakují, vyšší ID překreslí nižší. Sledujte poruchy
i mimo barevný pás a zaznamenejte poslední stabilní a první nestabilní počet.
Počet podporovaných ID není změřený limit překryvů v čase jednoho řádku.

Všechny BASIC příklady mají nastavitelnou základní adresu `BA`; výchozí
hodnota 49392 odpovídá `$C0F0`. Vyberte ji podle dekodéru hostitele.
Příklady specifické pro PGA2350 vyžadují uvedenou verzi API: grafické
příklady používají A3 nebo A4 a novější kompatibilní verzi, zvuk a SD A5/A6.
Starší [sprite demo](examples/sprites.bas) používá aktuální základní
adresu a indexy barev palety.

Regresní testy rendereru, příkazů, vrstev a portů běží pro všechny tři
profily desek skriptem [scripts/test-host.sh](scripts/test-host.sh)
(ve Windows například přes WSL; viz [CI a automatické testy](#ci-a-automatické-testy)).
Jde o hostitelské testy; neověřují VGA, PIO, DMA ani časování sběrnice.

## Struktura projektu

| Cesta | Obsah |
|---|---|
| [VGA-2350/](VGA-2350/) | Jediný zdrojový strom VGA firmwaru pro RP2040 i RP2350 |
| [VGA-2350/hardware/](VGA-2350/hardware/) | Ovladače desky, sběrnice, VGA, audia a LED (soubory `*_rp2040.c` pro RP2040) |
| [VGA-2350/core/](VGA-2350/core/) | Registry, videopaměť, terminál, sprity a vrstvy |
| [VGA-2350/graphics/](VGA-2350/graphics/) | Sestavení obrazových řádků |
| [VGA-2350/config/](VGA-2350/config/) | Konfigurace desky a parametrů obrazu |
| [VGA-2350/boards/](VGA-2350/boards/) | Konkrétní hardwarové profily |
| [common/](common/) | Sdílené pomocné hlavičky |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | Přehled modulu a toku dat |
| [docs/HARDWARE_PROFILES.md](docs/HARDWARE_PROFILES.md) | Hardwarové profily a PIO omezení |
| [docs/TECHNICAL_DEBT.md](docs/TECHNICAL_DEBT.md) | Potenciální rizika bez změny firmwaru |
| [busmon/](busmon/) | Samostatný monitor zápisů 65C02 přes USB |
| [PicoVGA-dokumentace.md](docs/PicoVGA-dokumentace.md) | Podrobná dokumentace a mapa znaků |
| [bus-test.bas](examples/bus-test.bas) | BASIC test zápisu a vizuální kontrola VRAM/CRAM |
| [stress-test.bas](examples/stress-test.bas) | BASIC test zápisu a scrollování |
| [bas.bas](examples/bas.bas) | Další BASIC test VGA |
| [build.bat](build.bat) | Sestavení VGA profilů, monitoru sběrnice nebo ACIA |
| [scripts/test-host.sh](scripts/test-host.sh) | Nativní regresní testy bez Pico SDK |
| [.github/workflows/ci.yml](.github/workflows/ci.yml) | Automatické sestavení a testy |
| [firmware/](firmware/) | Ověřené UF2 (A4 a A5) |
| [PCB/](PCB/) | Schémata, obrázky desek a výrobní podklady |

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
- Na RP2350 funguje základní čtení registrů; spolehlivost automatického
  posunu při rychlém opakovaném čtení `$C0F3` zůstává neověřená.
  Stav čtení na RP2040 se tím nemění.
- Bit `READY` je zatím trvale nastavený a není potvrzením přijetí zápisu.
- Maximální bezpečná rychlost sběrnice a rezerva mezi změnou směru převodníku
  a uvolněním datových pinů dosud nebyly změřeny. Nastavení 4 mA na GPIO není
  proudová ochrana proti konfliktu.
- Počet podporovaných ID není zárukou plynulých 60 Hz. Před změnou ukládání
  spritů bylo na RP2040-Zero změřeno 26 spritů 8×8 na stejných řádcích
  (27 už ne) a na PGA2350 38 (39 už ne); aktuální kód a Olimex V2
  zatím změřeny nejsou.
- RP2040-Zero zobrazuje 8 barev (zapojení RGB111), Olimex V2 a PGA2350 512;
  skutečné pořadí barev závisí na zapojení.
- Jednotný firmware API A6 byl zatím otestován na RP2040-Zero a PGA2350
  (test překryvu spritů); na Olimex V2 ověřen nebyl.

## Licence

Licence projektu zatím není stanovena. Před volbou licence a další distribucí je
nutné ověřit původ a podmínky použití všech převzatých částí, zejména fontu
a případných obrázků nebo schémat.
