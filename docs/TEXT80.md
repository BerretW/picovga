# Nativní 80sloupcový terminál (RP2350)

PGA2350 a Olimex RP2350 mají nový volitelný režim 80 × 25 znaků. Je to skutečných 640 pixelů na řádek, nikoli zúžený 4pixelový font. Znak má 8 × 16 fyzických pixelů (8 × 8 font, pouze svisle zdvojený); využívá stávající 640×480 VGA časování a 40řádkový horní/dolní okraj. Po resetu zůstává standardní 40 × 25. RP2040 režim 80 nepodporuje.

## Detekce a nastavení

- Starší API `$A6` zůstává platné. Nový firmware RP2350 přidává RESPONSE_BANK 12 (`BA+14`), vrací `$C8` jako příznak podpory. Před dotazem vyberte banku 0 (odpověď `$FF`), aby starší firmware nevrátil náhodně starou odpověď. Pro RP2350 použijte existující potvrzovací zápisy `$F0/$F1` do `BA+15`, počkejte na echo, přečtěte odpověď a nakonec obnovte ID zápisem `$F2` a banku 0. Viz dokumentace synchronizace SD.
- `CONTROL` (`BA+7`) bit 3 = 80 sloupců, 0 = 40. Ostatní bity zachovejte. Samotný zápis `$80` stále čistí aktuální obrazovku bez změny režimu.
- Přechod mezi režimy vymaže cílové textové pole, nastaví kurzor a VRAM ukazatel na nulu. Textová paměť a renderer jsou oddělené pro 40/80 sloupců; scanout přepne geometrii na hranici snímku.
- V 80sloupcovém režimu je CURSOR_X 0–79, CURSOR_Y 0–24. VRAM/CRAM mají každý 2000 bajtů ($000–$7CF); ADDR_HI bity 0–2 adresují horní část, bit 7 stále vybírá CRAM. V režimu 40 zůstává původní 1000bajtové pole i rozsah adresy.
- Znaky, paleta, inverze, kurzor, zavinování a scroll fungují stejnými příkazy. RP2350 výstup používá RGB333.
- 80sloupcový režim je určen pro samostatný terminál (`layers.mode == 0`). Bitmapové vrstvy/sprity zůstávají v původním rozlišení a režimu, 80sloupcový HUD nad nimi zatím není podporovaný. Aktivní grafický režim vypněte před použitím text80.

## Ruční zkouška na Project65

Po nahrání nového FW na RP2350 (kontrola skutečného monitoru je nutná):

```basic
10 POKE 49399,13
20 FOR I=0 TO 24
30 POKE 49396,0:POKE 49397,I
40 FOR J=0 TO 78
50 POKE 49392,65
60 NEXT J
70 NEXT I
80 POKE 49396,79:POKE 49397,0:POKE 49392,88
```

Adresy jsou pro standardní bázi `$C0F0`. K vypnutí režimu 80 vraťte CONTROL na hodnotu 5; k vymazání obrazovky použijte `$80`. Ověřte krajní sloupec, posun řádku, barevné atributy a návrat do 40 sloupců. Před pokusem s BASIC programem ponechte grafické vrstvy vypnuté. Program je ilustrativní; starý firmware nepoužívejte k zápisu režimu bez detekce.

## Ověření

Nativní testy kontrolují 2000 buněk, krajní sloupec 79, poslední 9bitový pixel a vycpávku DMA, scroll a přepnutí geometrie na hranici snímku. Testy PIO ověřují stávající kombinovaný 320/640 scanout. Fyzickou časovou rezervu rendereru a bus access praxi musí ověřit HW test; kompilaci UF2 ověří CI.
