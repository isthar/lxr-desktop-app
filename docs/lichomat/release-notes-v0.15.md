# LICHOMAT v0.15: notatki do wydania

> **Stan:** 0.15 czeka na pierwsze granie na LXR-02. Lista sprawdzeń na urządzeniu: U68–U70 w [hardware-checklist.md](hardware-checklist.md).

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02. Nie jest robiony, zatwierdzany ani wspierany przez Erica Synths.

**W 0.15 tło zostaje.** Zmieniasz wzorzec, kit albo cały projekt, a pod spodem dalej stoi to samo tło. Gałki na PLAY idą równiej i dają więcej.

## Instalacja

Przed instalacją skopiuj całą kartę SD na komputer.

1. Skopiuj `LXR_V2_LICHOMAT_0.15.img` do głównego folderu karty bez zmiany nazwy i usuń stamtąd każdy inny plik `LXR*.img`.
2. Wyłącz LXR, włóż kartę, przytrzymaj przycisk enkodera i włącz LXR. Trzymaj, aż pojawi się `LXR Updater`.
3. Poczekaj na `Update OK!`. Ekran startowy pokazuje `LICHOMAT` i `v0.15 unofficial`.

Powrót: usuń `LXR_V2_LICHOMAT_0.15.img` i zainstaluj tak samo 0.14 albo oficjalny `LXR_V2_V1.7.img` od Erica Synths. Updater się nie zmienia, a kity, wzorce, projekty i piosenki zostają na karcie. Komunikaty błędów updatera wyjaśnia [building.md](../building.md#troubleshooting) (po angielsku).

## Tło zostaje

- Gdy tło gra od co najmniej dwóch taktów, zmiana wzorca, kitu albo projektu już go nie rusza: ten sam akord, ta sama tonacja, podobna głośność. Tak samo przy dziesiątej zmianie z rzędu.
- Nowa stopa dalej je chowa, a `voi col mov gat snd` dalej na nie działają.
- **Nowe tło, z tego, co gra teraz:** PERF, potem BAR < dwa razy. Płynnie: BAR >, a gdy gałki dojadą, jeszcze raz BAR >.
- STOP pozwala mu wybrzmieć.
- Tło z intra na samych hi-hatach napełnia się od nowa, gdy wchodzi cały bit, w tej samej tonacji.
- Kit z własnym pogłosem (`lvl` powyżej 0) bierze przestrzeń dla siebie. Ze starego tła zostaje wtedy tonacja akordu i układ dźwięków `snd`.

## Gałki na PLAY

- **`voi` idzie równo.** W środku jest tyle tła, ile w 0.14 na 25, a koniec jest tak głośny jak był: na finał.

  | `voi` w 0.14 | 20 | 25 | 30 | 40 | 50 | 64 | 80 | 100 | 127 |
  |---|---|---|---|---|---|---|---|---|---|
  | `voi` w 0.15 | 61 | 64 | 68 | 76 | 84 | 95 | 104 | 114 | 127 |

- **`mov`** sięga głębiej i schodzi dłużej, przez sześć taktów. Gdy wraca stopa, schodzi w dwa.
- **`col`** ma więcej na obu końcach: cięższa piwnica, jaśniejsze powietrze.
- **`dub`** jest głośniejszy od jednej trzeciej gałki, a dalej w prawo także szerszy.
- **LFO i velocity** na tych gałkach idą tak daleko, jak jest miejsca: przy `mod` do 64 fala dochodzi do końca gałki i zawraca.
- Zaraz po włączeniu BAR < wpuszcza gotowe tło: `voi` 64, `snd` 28, `mov` 40, `col` w środku. To dobre miejsce na start.

Cała ściąga: [instrukcja](instrukcja.md#ściąga-granie-na-żywo).

## Drobne

- Dźwięki `snd` od początku mają właściwą głośność. W 0.14 po BAR < bywały przez osiem taktów nawet o 11 dB za głośne.
- Ze strony rytmu przycisk wyboru otwiera tę stronę brzmienia tego samego głosu. W 0.14 nic tam nie robił.
- BAR > z lądowaniem dokładnie na zmianie wzorca zabiera też to, co ustawiły ostatnie kroki starego wzorca.
- Autozapis nie zagra już jednego bloku audio dwa razy.

## Zgodność

- Żaden format pliku się nie zmienia. Kity, wzorce, projekty i piosenki z 1.7 i z 0.12–0.14 wczytują się jak dotąd.
- Kroki z własnym `voi` zapisane na 0.14 zagrają ciszej: dawną ilość daje wartość z tabeli wyżej.
- Ze wszystkimi gałkami PLAY w domu 0.15 gra jak 0.14, próbka w próbkę.

## Znane ograniczenia

- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, jak w oryginalnym firmware.
- Pozostałe ograniczenia 0.14 zostają.

## Licencja

LICHOMAT to wolne oprogramowanie na licencji GNU General Public License w wersji 3 (GPL-3.0-only), z dodatkowym zezwoleniem i warunkami z NOTICE.md; pełny kod źródłowy tego wydania jest w repozytorium pod tagiem `v0.15`. Nie ma żadnej gwarancji: instalacja jest na własne ryzyko, a Erica Synths go nie wspiera. „Erica Synths”, „LXR” i „LXR-02” to znaki towarowe Erica Synths, użyte tylko po to, by nazwać producenta, urządzenie, jego updater, jego oficjalny firmware i repozytorium tego firmware, oraz w nazwach plików aktualizacji, które muszą zaczynać się od `LXR`.
