# PicoVGA: protokol měření při stress testu

Formulář pro zaznamenání měření na sestavě RP2040-Zero + 65C02 během běhu
[stress-test.bas](../examples/stress-test.bas) a doplňkového [bus-test.bas](../examples/bus-test.bas).
Nenahrazuje schéma, datasheety součástek ani bezpečnostní kontrolu zapojení.

> **Bezpečnost:** Před měřením ověřte konkrétní zapojení a místa sond podle
> schématu. Nepřipojujte 5V signál přímo na GPIO RP2040. Zemní svorku
> osciloskopu připojte pouze na ověřenou společnou zem; ne na signál ani
> napájecí větev. Při změně zapojení nebo sond nejprve vypněte napájení.
> Měření na straně 5V provádějte jen sondou a přístrojem s odpovídajícím
> rozsahem. GPIO nastavené na 4 mA není ochrana proti elektrickému konfliktu.

## 1. Identifikace sestavy

| Položka | Záznam |
|---|---|
| Datum / čas | |
| Operátor | |
| RP2040-Zero / revize | |
| Deska / revize / schéma | |
| 65C02 / deska | |
| Převodník úrovní a zapojení DIR/OE | |
| Zdroj 5 V / zdroj 3,3 V | |
| Frekvence 65C02 | |
| PicoVGA firmware / commit | |
| Frekvence RP2040 podle firmware | 252 MHz (přetaktováno) |
| BASIC a hostitelský počítač | |
| VGA monitor / kabel | |
| Osciloskop / sondy / nastavení sond | |
| Multimetr | |
| Teplota okolí na začátku / konci | |

Použitá varianta a poznámky k odchylkám od schématu:

____________________________________________________________________________

## 2. Kontrola před zapnutím

- [ ] Porovnáno skutečné zapojení se schématem a označeny měřicí body.
- [ ] Ověřena společná zem mezi RP2040, převodníkem a 65C02.
- [ ] Při vypnutém napájení zkontrolovány zkraty mezi napájecími větvemi a zemí.
- [ ] Ověřeno, že napájení 65C02/USB nezpůsobí zpětné napájení vypnuté části.
- [ ] Sondy jsou nastavené na odpovídající útlum a mají dostatečné napěťové
  i frekvenční parametry.
- [ ] Zemní svorky sond jsou připojené na společnou zem.
- [ ] Zapsána skutečná poloha sond a orientace převodníku.

Odpor při vypnutém napájení (zaznamenat jen měřené dvojice):

| Mezi body | Naměřeno | Očekávání / zdroj limitu | Poznámka |
|---|---:|---|---|
| 5 V – GND | | | |
| 3,3 V – GND | | | |
| 5 V – 3,3 V | | | |

## 3. Multimetr — napájecí větve

Měřte na skutečných testovacích bodech nebo přímo podle schématu, ne podle
odhadu polohy vývodu. Limity doplňte z dokumentace zdroje, desky a převodníku;
formulář nepředepisuje toleranci.

| Větev / bod | Očekávaná hodnota a zdroj limitu | Před testem | Během zátěže | Po testu | Min./max. funkce DMM | Poznámky |
|---|---|---:|---:|---:|---|---|
| 5 V u vstupu převodníku (strana A) | | | | | | |
| 3,3 V u RP2040 / převodníku (strana B) | | | | | | |
| Další napájecí větev: __________ | | | | | | |

| Fáze testu | Čas měření | DMM min / max nebo kolísání | Reset / blikání / změna obrazu? |
|---|---|---|---|
| Klid před testem | | | |
| VRAM zápisy | | | |
| CRAM zápisy | | | |
| Scrollování | | | |
| Konec testu | | | |

Multimetr neumí ověřit krátké propady ani logické hrany. Pro rychlé změny
napájení použijte osciloskop.

## 4. Osciloskop — sběrnice

Na straně RP2040 jsou signály 3,3V. Podle konkrétního zapojení může být třeba
měřit i odpovídající signál na 5V straně převodníku. Nezaměňujte strany
převodníku; ověřte označení A/B a směr DIR/OE na desce.

**Nastavení záznamu**

| Parametr | Záznam |
|---|---|
| Časová základna / vzorkovací frekvence | |
| Vertikální rozsah / vazba | |
| Typ sondy / útlum | |
| Trigger (signál, hrana, úroveň) | |
| Délka záznamu / persistence | |
| Měřené body podle schématu | |

**Zachycené průběhy**

| Fáze | CH1 | CH2 | CH3 | CH4 / další | Trigger | Pozorování / název snímku |
|---|---|---|---|---|---|---|
| VRAM zápis: `/MEM_W` aktivní v 0 | | | | | | |
| CRAM zápis: `/MEM_W` aktivní v 0 | | | | | | |
| Čtení: `/MEM_R` aktivní v 0 | | | | | | |
| Čtení: datová sběrnice a DIR/OE | | | | | | |
| Reset během provozu, pokud testován | | | | | | |

**Časová měření** — zapište skutečné hodnoty, limity a jejich zdroj.

| Měřená vlastnost | Místo / podmínky | Min. | Typická | Max. | Limit / zdroj limitu | Výsledek |
|---|---|---:|---:|---:|---|---|
| `/MEM_W` low šířka pulzu | | | | | | |
| `/MEM_R` low šířka pulzu | | | | | | |
| `/CS` vůči `/MEM_W` — setup/hold | | | | | | |
| Adresa/data vůči aktivnímu zápisu | | | | | | |
| Doba od `/MEM_R` do platných dat | | | | | | |
| Změna směru DIR/OE při čtení | | | | | | |
| Překryv výstupů / známky contention | | | | | | |
| Jiná: __________________________ | | | | | | |

Kontrolujte zvlášť, zda se při čtení datová sběrnice nepřepne na výstup dříve,
než je bezpečně uvolněna druhou stranou. Zaznamenejte také špičky, zvonění,
překmity a rozdíl mezi hranami na obou stranách převodníku. Bez známých limitů
z datasheetu nelze naměřenou hodnotu označit za bezpečnou jen podle vzhledu.

## 5. Osciloskop — VGA výstup během zátěže

Firmware je navržen přibližně pro 640 × 480 při 60 Hz. Při 252MHz systémovém
takování vychází návrhové hodnoty přibližně na 25,2 MHz pro časování řádku,
31,75 µs na řádek, 3,81 µs pro aktivní HSYNC pulz, 16,67 ms na snímek
a 63,5 µs pro VSYNC pulz. Jsou to odvozené návrhové hodnoty, nikoli
garantované limity ani náhrada specifikace monitoru.

| Signál / bod | Měřená hodnota | Návrhová hodnota | Monitor synchronizuje? | Poznámka |
|---|---:|---:|---|---|
| HSYNC perioda | | ~31,75 µs | | |
| HSYNC low pulz | | ~3,81 µs | | |
| VSYNC perioda | | ~16,67 ms | | |
| VSYNC low pulz | | ~63,5 µs | | |
| R / G / B úroveň a pořadí barev | | dle schématu | | |
| Obraz během VRAM/CRAM zápisu | | stabilní obraz | | |
| Obraz během scrollování | | bez výpadku / artefaktů | | |

## 6. Průběh testu a výsledek

Spusťte nejprve [stress-test.bas](../examples/stress-test.bas). Test provede 7 000
zápisů do VRAM, 7 000 zápisů do CRAM a 120 řádků scrollování. Samostatný
[bus-test.bas](../examples/bus-test.bas) zapíše vizuální vzor do 16 buněk VRAM/CRAM
na adresách 248–263. Neprovádí automatické zpětné čtení; to vyžaduje
interpret BASICu s podporou `PEEK`. Na Olimex PICO2-XXL pro tuto kontrolu
spusťte [vga2350-rw.bas](../examples/vga2350-rw.bas) a zaznamenejte výsledek
`PASS` nebo první hlášenou neshodu.

| Pokus | BASIC test | Start | Konec | Počet opakování | Chyba / reset / artefakt |
|---|---|---|---|---:|---|
| 1 | | | | | |
| 2 | | | | | |
| 3 | | | | | |
| 4 | | | | | |

| Kontrola po testu | Ano / ne | Poznámka |
|---|---|---|
| Test doběhl do konce | | |
| Obraz zůstal synchronizovaný | | |
| Objevily se chybné znaky/barvy nebo bliknutí | | |
| 65C02 nebo RP2040 se resetoval / zatuhl | | |
| Napájecí hodnoty se vrátily do výchozího stavu | | |
| Viditelné poškození nebo nezvyklé zahřívání | | |

**Závěr**

- [ ] Bez závad v rozsahu provedených měření
- [ ] Závada nalezena — další provoz pozastaven
- [ ] Neprůkazné — chybí limit, měřicí bod nebo opakování

Závady, okolnosti a další kroky:

____________________________________________________________________________

____________________________________________________________________________

Jméno / podpis: ______________________________  Datum: ____________________
