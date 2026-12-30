# LICHOMAT v0.9: notatki do wydania (szkic)

> **Szkic.** Nieopublikowany. Gałąź `v0.9-perform`, potem `main`. Nic nie jest otagowane ani wydane. Na LXR sprawdzają to U46–U49 z `docs/lichomat/hardware-checklist.md`. Tekst wydania to część od „LICHOMAT to nieoficjalny firmware” do końca „Licencja”; dalsze sekcje są tylko dla Ciebie.

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02. Nie jest robiony, zatwierdzony ani wspierany przez Erica Synths. Wersja 0.9 bazuje na v0.8 i zostawia wszystko, co dały v0.1–v0.8. v0.9 jest do grania na żywo: **ekran PLAY** z filtrem, wysyłką do delaya i scatterem na gałkach, **rzut w delay** i **cofnięcie wszystkiego** jednym przyciskiem.

## Instalacja

Przed instalacją skopiuj całą kartę SD na komputer.

1. Skopiuj `LXR_V2_LICHOMAT_0.9.img` do głównego folderu karty bez zmiany nazwy i usuń stamtąd każdy inny plik `LXR*.img`.
2. Wyłącz LXR, włóż kartę, przytrzymaj przycisk enkodera i włącz LXR. Trzymaj, aż pojawi się `LXR Updater`.
3. Poczekaj na `Update OK!`. Ekran startowy pokazuje `LICHOMAT` i `v0.9 unofficial`.

Powrót: usuń `LXR_V2_LICHOMAT_0.9.img` i zainstaluj tak samo `LXR_V2_LICHOMAT_0.8.img` albo oficjalny `LXR_V2_V1.7.img`. Updater się nie zmienia.

## Nowe

### Ekran PLAY: `djf ech sct scd`

Drugi przycisk trybu otwiera teraz ekran PLAY. Gałki 1–4:

- `djf`: filtr DJ (w lewo dolnoprzepustowy, w prawo górnoprzepustowy, 64 płasko).
- `ech`: 0–127, ile dźwięku wchodzi do delaya. Echa, które już w nim są, grają dalej, więc `ech` 0 zostawia ogon do wybrzmienia. 127 brzmi jak 1.7. Działa, gdy slot efektu to `del`, na głosy z `out` `FX`.
- `sct`: rodzaj scatter.
- `scd`: głębokość scatter, `off` i 1–4.

Drugie naciśnięcie przycisku pokazuje `bpm rol mrp srt` jak w 1.7.

### Scatter

Sekwencer na chwilę gra kroki w innej kolejności, a głowica biegnie dalej pod spodem. `scd` `off` wraca tam, gdzie jest głowica, więc groove nie ucieka.

| `sct` | Co robi (`scd` 1 → 4) |
|---|---|
| `rep` | pętla kawałka: 8, 4, 2, 1 krok |
| `rev` | wstecz, w blokach 16, 8, 4, 2 kroków |
| `hlf` | każdy krok trwa 2, 3, 4, 8 kroków |
| `dbl` | skoki co 2, 3, 4, 6 kroków |
| `gat` | wycina co czwarty krok, co drugi, zostają ćwierćnuty, zostają kroki 1 i 9 |
| `rnd` | kroki w pomieszanej kolejności |

Małe litery zostawiają stopę (głos 1) w spokoju; wielkie (`Rep` … `Rnd`) mieszają też stopę. Ścieżki z własnym tempem (`tmp`) grają dalej po swojemu.

### Rzut w delay: SHIFT + krok 4

W trybie wykonawczym SHIFT + krok 4: dopóki trzymasz krok 4, wysyłka do delaya jest na 127. Z `ech` 0 daje to klasyczny rzut: jedno uderzenie werbla w echo.

### Cofnij wszystko: SHIFT + krok 8

W trybie wykonawczym SHIFT + krok 8: wszystkie ścieżki grającego wzorca wracają do ostatniego zapisu, filtr na 64, scatter i freeze wyłączone. Wyciszenia, sceny i kit zostają. Krok 8 bez SHIFT to dalej fill.

## Zmienione zachowanie

- Strona wykonawcza: pierwszy ekran to PLAY, drugi `bpm rol mrp srt`. Wcześniej drugi ekran miał `shu scn djf djr`.
- `scn` ma własny ekran w menu globalnym, zaraz za stroną CPU (piąte SHIFT + krok 12). `shu` jest w menu globalnym (podstrona 1), `djr` na stronie FX (trzecia podstrona).
- Ekran startowy pokazuje `v0.9 unofficial`.

## Zgodność

- Żaden format pliku się nie zmienia. Wartości ekranu PLAY się nie zapisują; po włączeniu `djf` 64, `ech` 127, `sct` `rep`, `scd` `off`.
- `ech`, `sct`, `scd`, rzut i cofnięcie są tylko w menu i na przyciskach, bez MIDI i NRPN.

## Znane ograniczenia

- Przy `d/w` slotu 127 głosy z `out` `FX` grają tylko z delaya, więc przy `ech` 0 milkną. Do rzutów ustaw `d/w` ok. połowy.
- Scatter wchodzi i schodzi po mniej więcej jednym kroku.
- Cofnięcie wraca do ostatniego zapisu: niezapisane zmiany kroków też przepadają.
- Ograniczenia v0.1–v0.8 zostają.

## Licencja

LICHOMAT to wolne oprogramowanie na licencji GNU General Public License w wersji 3 (GPL-3.0-only), z dodatkowym zezwoleniem i warunkami z NOTICE.md; pełny kod źródłowy jest w repozytorium. Nie ma żadnej gwarancji: instalacja jest na własne ryzyko, a Erica Synths go nie wspiera. „Erica Synths”, „LXR” i „LXR-02” to znaki towarowe Erica Synths, użyte tylko po to, by nazwać producenta, urządzenie, jego updater, jego oficjalny firmware i repozytorium tego firmware, oraz w nazwach plików aktualizacji, które muszą zaczynać się od `LXR`.

## Jak to sprawdzono (tylko dla Ciebie)

- Testy na hoście: 152, wszystkie przechodzą pod UBSan i pod ASan + UBSan. Nowe: SC1–SC6 (scatter w rdzeniu sekwencera), DS1 (wysyłka i rzut w delayu), dwa testy przycisków (rzut, cofnięcie).
- Emulator: 363 testy, w tym wszystkie złote rendery bez zmian (delay przy `ech` 127 gra bit w bit jak w 0.8). Nowy `V09_perform`: `gat` 3 i `Gat` 4 grają właściwe kroki, rotacja stopy i SHIFT + krok 8 wracają do zapisu.
- Pamięć: DTCM + RAM 470 464 z 471 032 B (+132 B wobec v0.8).

## Co sprawdzić na LXR (tylko dla Ciebie)

Na własnym projekcie, sam LXR: U46 ekran PLAY i filtr, U47 scatter, U48 wysyłka i rzut, U49 cofnięcie.
