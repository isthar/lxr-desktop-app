# LICHOMAT v0.13: notatki do wydania

<!-- Szkic. Przed wydaniem: liczby testów i pamięci z kodu wydania, stan na urządzeniu, SHA-256 pliku. -->

> **Stan:** 0.13 nie był jeszcze na żadnym LXR-02. Sprawdziły go testy na komputerze, emulator i symulator cykli. Na urządzeniu grał dotąd 0.12. Lista sprawdzeń: U57–U61 w [hardware-checklist.md](hardware-checklist.md).

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02. Nie jest robiony, zatwierdzany ani wspierany przez Erica Synths. Wersja 0.13 to 0.12 i cztery nowe rzeczy: **rodzaje przestrzeni `voi`** (pokój, skrzek, metal, ryk), **stopa pod palcem**, **ekran, który mówi, co robią klawisze**, i niższe szczyty obciążenia procesora.

## Instalacja

Przed instalacją skopiuj całą kartę SD na komputer.

1. Skopiuj `LXR_V2_LICHOMAT_0.13.img` do głównego folderu karty bez zmiany nazwy i usuń stamtąd każdy inny plik `LXR*.img`.
2. Wyłącz LXR, włóż kartę, przytrzymaj przycisk enkodera i włącz LXR. Trzymaj, aż pojawi się `LXR Updater`.
3. Poczekaj na `Update OK!`. Ekran startowy pokazuje `LICHOMAT` i `v0.13 unofficial`.

Powrót: usuń `LXR_V2_LICHOMAT_0.13.img` i zainstaluj tak samo 0.12 albo oficjalny `LXR_V2_V1.7.img` od Erica Synths. Updater się nie zmienia, a kity, wzorce, projekty i piosenki zostają na karcie. Komunikaty błędów updatera wyjaśnia [building.md](../building.md#troubleshooting) (po angielsku).

## Nowe

Wszystko jest na ekranach PLAY (przycisk PERF).

### Rodzaje przestrzeni: SHIFT + krok 1

Podnieś `voi` do ok. 90. Każde SHIFT + krok 1 włącza następny rodzaj, a LCD pokazuje jego nazwę. To samo ustawia `vkd` na czwartym ekranie, za `srt`.

| LCD | Co słychać |
|---|---|
| `void: room` | ciemny pokój, ten sam co w 0.12 |
| `void: screech` | skrzek: po uderzeniach odzywa się wycie, skacze w górę albo w dół i wraca |
| `void: metal` | ciemny, rozstrojony metal, z każdym uderzeniem na innym tonie |
| `void: roar` | ryk: pokój rwany na warkot, który narasta do następnej stopy |

Przy tym samym położeniu gałki każdy rodzaj jest mniej więcej tak głośny jak pokój, a miks z przodu się nie zmienia. Rodzaj nie zapisuje się nigdzie: po włączeniu LXR gra `room`. Powroty do domu (kroki 5, 7 i 8) go nie ruszają.

### Stopa pod palcem: SHIFT + krok 2

Dopóki trzymasz krok 2, stopa milczy, a cała reszta gra dalej. Puść chwilę przed jedynką, a stopa wraca dokładnie na jedynce. Puszczona tuż po jedynce, w pierwszej szesnastce taktu, wraca na drugiej ćwierćnucie. LCD mówi, gdzie: `kick on the 1` albo `kick on the 2`. Wyciszenia i sceny zostają, jak były.

### Ekran mówi, co robią klawisze

- Trzymaj samo SHIFT: kroki 1–8 świecą, a po chwili LCD pokazuje na zmianę `5home 6land / 7morph 8undo` i `1void 2kick / 3freeze 4throw`. Cofanie to kroki 5, 7 i 8.
- Kroki 5 i 7 mrugają, gdy jest co cofać.
- Po naciśnięciu LCD potwierdza ruch (`home`, `undo`, `kick out`), a morf odlicza takty do lądowania.
- Gdy LXR stoi, kroki 2 i 6 odpowiadają `not playing`.

### Niższe szczyty obciążenia

- W symulatorze cykli, przy wszystkich efektach na maksimum, najcięższy blok audio zajmuje najwyżej ok. 79 % czasu, w 0.12 ok. 92 % (29 kitów, model pesymistyczny).
- Skrzek, metal i ryk biorą ok. 1,5 punktu procentowego więcej niż pokój.
- Na LXR-02 jeszcze nie ma odczytu. 0.12 pokazywał `CPU` 70 i `pk` 92.

## Zmienione zachowanie

- PLAY i strona rytmu zawsze otwierają się na pierwszym ekranie.
- SHIFT + kroki 1 i 2 na PLAY nic wcześniej nie robiły. Poza PLAY dalej obracają ścieżkę.
- Zmiana kroku albo wyciszenie w ciągu 3,6 ms po szesnastce obejmuje też uderzenia następnej, które swing albo humanize przesuwa przed nią.

## Zgodność

- Żaden format pliku się nie zmienia. Kity, wzorce, projekty i piosenki z 1.7 i z 0.12 wczytują się jak dotąd.
- Kity i `room` brzmią jak w 0.12, co do bitu.
- Nowe rzeczy są tylko w menu i na przyciskach, bez MIDI i NRPN.

## Znane ograniczenia

- Rodzaje `voi` są zmierzone, ale nikt nie grał ich jeszcze na LXR-02.
- `metal` przy jednym stałym, mocnym tonie w kicie potrafi zmieniać głośność z taktu na takt.
- Gdy `djf` stoi na końcu, z miksu zostaje mało, a przestrzeń gra dalej: skrzek jest wtedy sam na wierzchu.
- Stopa z rolki trzymanej ręką (krok 1) gra mimo SHIFT + krok 2.
- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, jak w oryginalnym firmware.
- Pozostałe ograniczenia 0.12 zostają.

## Licencja

LICHOMAT to wolne oprogramowanie na licencji GNU General Public License w wersji 3 (GPL-3.0-only), z dodatkowym zezwoleniem i warunkami z NOTICE.md; pełny kod źródłowy tego wydania jest w repozytorium pod tagiem `v0.13`. Nie ma żadnej gwarancji: instalacja jest na własne ryzyko, a Erica Synths go nie wspiera. „Erica Synths”, „LXR” i „LXR-02” to znaki towarowe Erica Synths, użyte tylko po to, by nazwać producenta, urządzenie, jego updater, jego oficjalny firmware i repozytorium tego firmware, oraz w nazwach plików aktualizacji, które muszą zaczynać się od `LXR`.

## Jak to sprawdzono

- Testy na hoście: 286, emulator: 374 (jeden pominięty), wszystkie pozostałe przechodzą.
- `room` i kity są porównane z 0.12 próbka po próbce.
- Koszt CPU jest policzony w symulatorze cykli na 29 kitach.
- Na LXR-02: jeszcze nic, patrz „Stan” na początku.
