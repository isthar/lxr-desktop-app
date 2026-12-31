# LICHOMAT v0.12: notatki do wydania

> Wydanie `v0.12` w `isthar/lxr-desktop-app` to pierwsze z gotowym plikiem aktualizacji. 0.10 i 0.11 były próbami i nie wyszły, więc dla czytelnika 0.12 idzie po 0.9. **Stan:** 31 grudnia 2026 firmware 0.12 został wgrany na jeden LXR-02 i na nim grał: start, `voi`, `dub`, `drt`, cztery gałki scatter i odczyt CPU. Pełna lista sprawdzeń na urządzeniu jest jeszcze otwarta: U50–U56 w [hardware-checklist.md](hardware-checklist.md).

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02. Nie jest robiony, zatwierdzony ani wspierany przez Erica Synths. Wersja 0.12 bazuje na v0.9 i zostawia to, co dały v0.1–v0.9, poza ekranem `djf ech sct scd`. Nowe są **efekty na całym miksie**, **scatter w czterech częściach**, **powroty do domu** na przyciskach kroków i **strona rytmu**. Głosy, pogłos i efekty zajmują dużo mniej CPU.

## Instalacja

Przed instalacją skopiuj całą kartę SD na komputer.

1. Skopiuj `LXR_V2_LICHOMAT_0.12.img` do głównego folderu karty bez zmiany nazwy i usuń stamtąd każdy inny plik `LXR*.img`.
2. Wyłącz LXR, włóż kartę, przytrzymaj przycisk enkodera i włącz LXR. Trzymaj, aż pojawi się `LXR Updater`.
3. Poczekaj na `Update OK!`. Ekran startowy pokazuje `LICHOMAT` i `v0.12 unofficial`.

Powrót: usuń `LXR_V2_LICHOMAT_0.12.img` i zainstaluj tak samo oficjalny `LXR_V2_V1.7.img` od Erica Synths. Updater się nie zmienia, a kity, wzorce, projekty i piosenki zostają na karcie; 1.7 wczytuje je bez nowych ustawień. Komunikaty błędów updatera wyjaśnia [building.md](../building.md#troubleshooting) (po angielsku).

## Nowe

### Ekrany PLAY

Drugi przycisk trybu (tryb wykonawczy) otwiera ekran PLAY, każde kolejne naciśnięcie pokazuje następny. Gdy strona głosu stoi na drugim ekranie, PLAY otwiera się od razu na ekranie 2.

| Ekran | Gałki 1–4 |
|---|---|
| 1 | `djf` filtr DJ, `dub` echo, `voi` przestrzeń, `drt` brud |
| 2 | `gst` ghosty, `rol` rozpęd, `tri` trzy na cztery, `gap` dziury |
| 3 | `bpm` tempo, `rrt` tempo rolek (dawne `rol`), `wrp` warp, `mrp` morph kitu |
| 4 | `srt` jak w 1.7 |

Na 0 efekt i scatter nic nie robią; `djf` i `wrp` nic nie robią na 64. Dawnych `ech`, `sct` i `scd` już nie ma.

Na początek: puść wzorzec i kręć samym `voi` (ekran 1, gałka 3). Do ok. 40 jest bardzo ciche, najwięcej dzieje się od 64 do 100.

- `djf`: filtr DJ z charakterem: im dalej od środka, tym mocniej miks jest w niego wpychany, z rezonansem po drodze.
- `dub`: echo taśmowe całego miksu bez dołu stopy, z lewej co ósemkę z kropką, z prawej co ósemkę, z każdym powtórzeniem ciemniejsze i brudniejsze. Od trzech czwartych gałki podtrzymuje się samo, ale zostaje pod miksem.
- `voi`: ciemna, powoli płynąca przestrzeń za miksem. Stopa ją przygniata, przed następną wraca. Sam miks zostaje, jaki był. Korzysta z pogłosu kitu, więc przy podkręconym `voi` jego wybrzmienie bywa dłuższe.
- `drt`: miks przez przesterowany stopień, dół osobno.
- `wrp`: przesunięcie częstotliwości; blisko środka niekończący się phaser, dalej metal. Razem z `dub` każde powtórzenie echa odjeżdża coraz dalej.

### Scatter w czterech częściach

Każda część gra w każdym takcie, słychać ją od pierwszych kroków gałki i tylko rośnie.

| Gałka | Co robi |
|---|---|
| `gst` | dodaje ciche szesnastki: najpierw hi-hat w każdej ćwiartce, od 9 werbel i perkusja szesnastkę przed własnym akcentem |
| `rol` | ostatnia szesnastka każdej ćwiartki w 1/32, od 9 rozpęd werbla w jedynkę |
| `tri` | perkusja, potem hi-haty przechodzą na co trzecią szesnastkę |
| `gap` | zjada każdą ćwiartkę od końca; backbeat od 73, stopa na samym końcu, od 85 |

Pierwsza szesnastka taktu zostaje. Części grają na głosach, które słychać: bez wyciszonych, bez tych ze ściągniętym faderem i bez ścieżek z własnym tempem.

### SHIFT + krok na ekranach PLAY

„Dom” to położenie gałki, w którym efekt albo scatter nic nie robi. Wraca do niego dziewięć gałek: `djf dub voi drt`, `gst rol tri gap` i `wrp`. `bpm`, `rrt`, `mrp` i `srt` zostają, jak były.

| Krok | Co robi |
|---|---|
| 3 | freeze pogłosu, jak dotąd |
| 4, trzymany | rzut w echo `dub`, niezależnie od gałki |
| 5 | efekty i scatter od razu do domu, ogony ucięte, freeze wyłączony |
| 6, trzymany | lądowanie: stopa znika, groove się zagęszcza; po puszczeniu cały wzorzec wraca na jedynce następnego taktu (puszczone w ostatniej ćwierćnucie: takt później), efekty i scatter są w domu. Działa, gdy LXR gra |
| 7 | morf: gałki same wracają do domu i lądują na początku czterotaktowej frazy, najwcześniej za dwa takty; drugie naciśnięcie: od najbliższego taktu. Gałka ruszona po drodze zostaje tam, gdzie ją ustawisz |
| 8 | cofnięcie: kroki i długości ścieżek grającego wzorca wracają do ostatniego zapisu, efekty i scatter do domu; wyciszenia, `tmp`, `swg` i szablony zostają |

SHIFT + kroki 1 i 2 (rotacja) nic tam nie robią, żeby pomyłka nie przesunęła ścieżki. Krok 8 bez SHIFT to dalej fill.

### Strona rytmu

W trybie głosów kliknij głos, który jest już wybrany; drugi klik wraca do jego brzmienia. SHIFT + drugi przycisk trybu też ją otwiera, jak dawną stronę ścieżki. Ekrany: `clv len dst swg`, `hmt hmv dly rot`, `tpl amt tmp`, `vtp vdp sav`, dalej generator.

- `clv`: 20 gotowych rytmów po jednym takcie: `4x4 ofb bck o16 gal rlb 3o4 tre cin s32 s23 r32 r23 bos shi suk gah sam dem hrd`. W trybie edycji widać długą nazwę. `---` przywraca własne kroki, ale tylko do pierwszej ręcznej zmiany kroku na gotowym rytmie; `len` zostaje.
- `len`: długość 1–64. Rytm zostaje na miejscu, jest tylko ucinany.
- `dst`: tyle uderzeń, rozłożonych równo na długości; to wyłącza `clv`.
- `swg`: swing tego głosu, 0–100 (100 to triola). Ustawia `tpl` i `amt`.
- `rot`: obrót gotowego rytmu albo rozłożonych uderzeń, 0–15.

Kroki klika się jak zwykle, także na gotowym rytmie. To zwykłe kroki, zapisują się ze wzorcem.

### Bezpiecznik

Gdy brakuje CPU, efekty znikają po kolei (`voi`, `wrp`, `drt`, `dub`), aż reszta się zmieści, i same wracają, gdy przez ok. 2 sekundy jest miejsce. Brak mocy słychać jako brak efektu, a nie jako zepsuty dźwięk. Obciążenie pokazuje strona CPU: SHIFT + krok 12, aż pojawi się `CPU ..% pk ..%`.

### Mniej CPU

- W symulatorze cykli ciężki kit ze wszystkimi efektami zajmował w próbnej 0.11 ok. 97 % bloku audio, w 0.12 zajmuje ok. 54 %.
- Na LXR-02 strona CPU pokazała `CPU` 70 i `pk` 92 przy `voi`, `dub`, `wrp` i `drt` na maksimum.
- Kity brzmią tak samo: głosy liczą to samo co do bitu, a pogłos różni się ostatnim bitem w pojedynczych próbkach.

## Zmienione zachowanie

- Ekran PLAY ma nowe gałki i cztery ekrany zamiast dwóch; `rol` to teraz część scatter, a tempo rolek to `rrt`.
- Trzymana rolka narasta przez pierwszą ćwiartkę, zamiast od razu grać głośno.
- Rzut (SHIFT + krok 4) idzie w echo `dub`, a nie w delay z kitu. Delay z kitu gra jak w 0.8, zawsze z pełną wysyłką.
- Na stronie ścieżki `stp` to teraz `dst`, `len` sięga 64, `tmp` jest na trzecim ekranie, a `mrp` tylko na ekranie PLAY.

## Poprawki

- Spóźniony blok audio już się nie gubi. Wcześniej połowa bufora mogła grać w kółko, co było słychać jako głośne brzęczenie.
- Kompresor kitu ogranicza sygnał, zamiast go zawijać przy dużym wzmocnieniu.
- Fala sampla o numerze powyżej 99 nie wychodzi już poza swoje miejsce w menu.

## Zgodność

- Żaden format pliku się nie zmienia. Kity, wzorce, projekty i piosenki z 1.7 wczytują się jak dotąd, a 1.7 dalej wczytuje pliki LICHOMAT, bez nowych ustawień.
- Efekty i scatter z ekranów PLAY się nie zapisują; po włączeniu są w domu.
- Nowe ustawienia są tylko w menu i na przyciskach, bez MIDI i NRPN.

## Znane ograniczenia

- Sprawdzony na jednym LXR-02. Pełna lista sprawdzeń jest jeszcze otwarta.
- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, tak jak w oryginalnym firmware. Na żywo lepiej nie zapisywać.
- Przy ciężkim kicie i wszystkich efektach na maksimum zapas CPU jest mały i może zadziałać bezpiecznik.
- SHIFT + krok 8 wraca do ostatniego zapisu: niezapisane zmiany kroków przepadają.
- Ograniczenia v0.1–v0.9 zostają, poza tymi, które dotyczyły `ech`, `sct` i `scd`.

## Licencja

LICHOMAT to wolne oprogramowanie na licencji GNU General Public License w wersji 3 (GPL-3.0-only), z dodatkowym zezwoleniem i warunkami z NOTICE.md; pełny kod źródłowy tego wydania jest w repozytorium pod tagiem `v0.12`. Nie ma żadnej gwarancji: instalacja jest na własne ryzyko, a Erica Synths go nie wspiera. „Erica Synths”, „LXR” i „LXR-02” to znaki towarowe Erica Synths, użyte tylko po to, by nazwać producenta, urządzenie, jego updater, jego oficjalny firmware i repozytorium tego firmware, oraz w nazwach plików aktualizacji, które muszą zaczynać się od `LXR`.

## Jak to sprawdzono

- Testy na hoście: 240, emulator: 367 (jeden pominięty), wszystkie pozostałe przechodzą.
- Nowe pętle głosów i filtra są porównane z kodem 1.7, a pogłosu z poprzednim kodem, próbka po próbce.
- Koszt CPU jest policzony w symulatorze cykli na 29 kitach.
- Pamięć: DTCM + RAM 496 980 B, budżet projektu 498 568 B.
- Na LXR-02: patrz „Stan” na początku i tabela wyników w [hardware-checklist.md](hardware-checklist.md).
