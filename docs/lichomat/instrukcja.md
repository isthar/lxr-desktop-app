# LICHOMAT 0.15: instrukcja

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02, zbudowany na fw 1.7. Erica Synths go nie robi, nie zatwierdza
i nie wspiera.

- Instalacja i droga z powrotem: [Instalacja i powrót](#instalacja-i-powrót).
- Pierwszy groove krok po kroku: [praca z LICHOMAT](praca-z-lichomat.md).
- **Stan:** 0.15 grał na jednym LXR-02; pełna [lista sprawdzeń](hardware-checklist.md) jest jeszcze otwarta.

## Ściąga: granie na żywo

**Naciśnij PERF** (drugi przycisk trybu, nie przycisk startu). To ekran PLAY: cztery gałki i dwie strony. Każde następne
PERF przechodzi na drugą stronę i z powrotem. Na drugiej dioda PERF mruga.

| Gałka | Strona 1 | Strona 2 |
|---|---|---|
| 1 | `djf`: filtr bitu, tło i echo grają dalej. W lewo zostaje dół, w prawo góra | `mov`: tło samo jaśnieje i ciemnieje w szesnastu taktach |
| 2 | `dub`: echo w tempie. Od ok. 105 podtrzymuje się samo | `gat`: bit tnie tło, nigdy rytmu. Do środka pompuje, dalej zostaje sam offbeat |
| 3 | **`voi`: ile tła** | `snd`: wyciąga z tła cichy akord i dokłada dalekie dźwięki |
| 4 | **`col`: jaka barwa tła**, od ciemnego dołu do samego powietrza | `drt`: brud na całym miksie |

| Strona 1 | Strona 2 |
|---|---|
| ![Strona 1 ekranu PLAY w emulatorze: djf, dub, voi, col](img/emu-play.png) | ![Strona 2: mov, gat, snd, drt](img/emu-play2.png) |

- Zacznij od BAR <: wpuszcza gotowe tło, `voi` 64, `col` 64, `snd` 28, `mov` 40. Ostatnia ćwiartka `voi` jest głośna: to
  zapas na break albo finał.
- **Zmień wzorzec, kit albo projekt: tło zostaje,** zmieniają się tylko bębny. Wzorzec: SHIFT + krok 16, krok z numerem.
  Kit: trzymaj LOAD, naciśnij krok 8, puść LOAD, wybierz enkoderem i naciśnij go. Potem PERF i jesteś znów na PLAY.
- **Nowe tło, z tego, co gra teraz:** PERF, potem BAR < dwa razy. Na stronie wyboru wzorca BAR < i BAR > zmieniają bank.
- `djf` i `col` nic nie zmieniają na 64, reszta na 0. `col`, `mov` i `gat` działają na tło z `voi` i `snd`: bez niego ich
  nie słychać. `col` rozjaśnia też echo `dub`.
- **Wycisz stopę** (dla tła to zawsze głos 1): tło samo się otwiera, prawie całe już w pierwszym takcie. Na kicie z
  głośnym własnym pogłosem może przycichnąć. Stopa wraca i w dwa takty je chowa.

### Do domu i z powrotem: BAR < i BAR >

| Przycisk | Co robi |
|---|---|
| **BAR <** | słychać coś z gałek: wszystkie osiem do domu, od razu. Nie słychać nic: **wraca całe ostatnie ustawienie**, tylko `djf`, `mrp` i freeze zostają w domu |
| **BAR >** | to samo, ale płynnie: dojeżdża na początek czterotaktu, a LCD odlicza takty. Jedzie co najmniej dwa: naciśnięty w trzecim albo czwartym takcie ląduje na końcu następnego czterotaktu. Naciśnięty jeszcze raz ląduje już na najbliższym takcie |

- Dioda BAR < świeci, gdy jest co zabrać do domu. BAR > mruga po drodze.
- Gałka ruszona po drodze zostaje w Twojej ręce.
- Zaraz po włączeniu gałki są w domu, więc BAR < od razu wpuszcza gotowe tło (`voi` 64, `snd` 28, `mov` 40), a BAR >
  wprowadza je płynnie.
- **Dwa razy BAR < to nowe tło:** stare znika, a wraca to samo ustawienie zrobione z tego, co gra teraz.
- Wzorzec, tempo i wyciszenia zostają.

### Pod krokami

| Na PLAY | Co robi |
|---|---|
| krok 1–7, trzymany | rolka na tym głosie |
| krok 8, trzymany | fill |
| krok 9–16 | scena mute; zapis: COPY + krok 9–16 |
| głos | wycisza i odcisza |
| SHIFT + **krok 8** | undo: kroki wzorca wracają do ostatniego zapisu, gałki zostają |
| SHIFT + **krok 13** | zapisany kit od razu, zapisany wzorzec od końca pętli; gałki zostają |

- Trzymane SHIFT przypomina na LCD: `8undo   13reload`. Obu nie da się cofnąć, a po kroku 13 przepada wszystko, co nie
  jest zapisane w kicie i we wzorcu. Dlatego **przed graniem zapisz jedno i drugie**. LCD pokaże `success!`, a PERF wraca
  na PLAY:
  - wzorzec: trzymaj SAVE, naciśnij krok 16, **puść SAVE**, naciśnij krok z numerem wzorca;
  - kit, w swoim slocie: trzymaj SAVE, naciśnij krok 8, puść SAVE, naciśnij enkoder dwa razy.
- **Tempo:** enkoder o jedno kliknięcie w lewo od `djf`, dioda PERF gaśnie. Naciśnij go i kręć: 1 BPM na kliknięcie.
  PERF wraca na PLAY.
- Efekt sam zniknął? Zabrakło mocy procesora. Skręć któryś z efektów, a wróci sam.
- Projekt zapisuj, gdy LXR stoi.

Głosy: 1–3 bębny (`drum`), 4 werbel, 5 clap i talerz, 6 hi-hat zamknięty, 7 hi-hat otwarty.

### Rytm kanału w skrócie

- Z PLAY wyjdź przyciskiem VOICE (pierwszy przycisk trybu). Klikaj głos, aż LCD pokaże `clv`. Następne kliknięcie wraca
  do dźwięku.
- `clv` (clave): gotowy rytm, 20 sztuk. `---` przywraca Twój własny, ale **tylko dopóki nie klikniesz kroku**. Potem
  własny wraca już tylko z zapisu: SHIFT + krok 8 na PLAY.
- `len`: długość 1–64. `dst`: ile uderzeń, rozłożonych równo. `swg`: swing 0–100.
- Kroki 1–16 klikasz jak zwykle. Enkoder w prawo: `hmt hmv dly rot`, szablony, tempo ścieżki, generator.

## Spis treści

- [Granie na żywo: ściąga](#ściąga-granie-na-żywo), [BAR < i BAR >](#do-domu-i-z-powrotem-bar--i-bar-),
  [rytm w skrócie](#rytm-kanału-w-skrócie)
- [Instalacja i powrót](#instalacja-i-powrót)
- [Gdzie co jest](#gdzie-co-jest)
- [Granie na żywo](#granie-na-żywo): tło, echo, brud, modulacja gałek, rolki, fill, sceny, bezpiecznik
- [Rytm kanału](#rytm-kanału): gotowe rytmy, tempo ścieżki, szablony, [generator](#generator-wzorców)
- [Krok](#krok): mikrotiming, warunki, slide, nagrywanie
- [Brzmienie i efekty](#brzmienie-i-efekty): pogłos, freeze, rumble, delay, filtr DJ, velocity i głośność
- [MIDI i zegar](#midi-i-zegar): [zegar z zewnątrz](#zegar-z-zewnątrz); [ustawienia i CPU](#ustawienia-i-cpu)
- [Pliki](#pliki): zapis kitu, co się gdzie zapisuje, [zgodność z 1.7](#zgodność-z-17); [linki](#linki)

## Instalacja i powrót

**Najpierw skopiuj całą kartę SD na komputer.**

1. Pobierz `LXR_V2_LICHOMAT_0.15.img`: na [stronie wydań](https://github.com/isthar/lxr-desktop-app/releases) znajdź
   0.15. Zawiera wszystko z wcześniejszych wersji, więc wystarczy jedna instalacja.
2. Skopiuj plik do głównego folderu karty, bez zmiany nazwy. Usuń stamtąd każdy inny `LXR*.img`: updater instaluje
   pierwszy, który znajdzie.
3. Wyłącz LXR i włóż kartę. Trzymaj przycisk enkodera i włącz LXR. Puść, gdy pojawi się `LXR Updater`.
4. Poczekaj na `Update OK!`. LXR uruchomi się sam i pokaże `LICHOMAT` i `v0.15 unofficial`.

**Ekran został ciemny?** Usuń z karty plik 0.15, skopiuj na nią poprzedni albo oficjalny i zainstaluj tak samo.
Komunikaty błędów updatera (np. karta w exFAT) wyjaśnia po angielsku [building.md](../building.md#troubleshooting).

**Powrót do oficjalnego firmware'u:** usuń z karty `LXR_V2_LICHOMAT_0.15.img`, skopiuj na nią `LXR_V2_V1.8.img` z
[wydań Erica Synths](https://github.com/erica-synths/lxr-desktop-app/releases) albo swój 1.7 i zainstaluj go tak samo.
Updater się nie zmienia. Kity, wzorce, projekty i piosenki zostają na karcie, a 1.8 i 1.7 wczytują je bez nowych
ustawień: [zgodność z 1.7 i 1.8](#zgodność-z-17). Po angielsku:
[building.md](../building.md#going-back-to-the-official-firmware).

## Gdzie co jest

- **Przyciski trybu**, od lewej: VOICE, PERF, LOAD, SAVE. **Przyciski wyboru** 1–8: OSC, AEG, MOD, FM, CLICK, FILTER,
  LFO, MIX. Przycisk startu to tutaj START, a PLAY to ekran pod PERF.
- **Ścieżka** to kroki jednego głosu we wzorcu. **Strona rytmu** to dawna strona ścieżki: kliknij wybrany głos jeszcze
  raz albo naciśnij SHIFT + PERF.
- Granie na żywo jest całe w [ściądze](#ściąga-granie-na-żywo).

**Rytm kanału**

| Funkcja | Gdzie | Na LCD |
|---|---|---|
| Gotowy rytm, długość, równy rozkład, swing | strona rytmu, ekran 1 | `clv len dst swg` |
| Humanize czasu i głośności, opóźnienie, obrót | ekran 2 | `hmt hmv dly rot` |
| Szablon groove, tempo ścieżki | ekran 3 | `tpl amt tmp` |
| Szablon głośności, zapis własnego szablonu | ekran 4 | `vtp vdp sav` |
| Generator wzorców; `und` cofa jedną ścieżkę | ekrany 5–7 | `typ sty den lev`, `var not sed und`, `src shf` |
| Rotacja kroków | SHIFT + krok 1 albo 2, poza PLAY | |

**Krok**

| Funkcja | Gdzie | Na LCD |
|---|---|---|
| Velocity, nuta, prawdopodobieństwo i warunki, slide | VOICE na stronie głosu, potem krok | `vel nte prb sld` |
| Ratchet, shift, mikrotiming | ten sam krok jeszcze raz | `flm shf mic` |
| Czas slide (Drum 1–3) | OSC, drugi ekran | `slt` |
| Nagrywanie z mikrotimingiem | SHIFT + REC | `trk rqn` |
| Zerowanie mikrotimingu ścieżki | SHIFT + COPY, enkoder na ostatni cel | `clear [micro]?` |

**Brzmienie i efekty**

| Funkcja | Gdzie | Na LCD |
|---|---|---|
| Slot efektu | SHIFT + krok 15 | `typ out d/w` |
| Pogłos, freeze, delay z tempem | SHIFT + krok 15 drugi raz | `lvl siz dec ton`, `pre mod frz syn` |
| Rumble, filtr DJ | SHIFT + krok 15 trzeci raz | `dck ddp djf djr` |
| Velocity → głośność głosu | MOD, drugi ekran dla głosów 1–4, pierwszy dla 5–7 | `dst amt vol` |
| Głośność głosu, wysyłka na szynę FX | MIX, ekrany 1 i 2 | `vol`, `out` |

**MIDI i zegar, ustawienia i CPU:** menu globalne, SHIFT + krok 12

| Naciśnięcie | Na LCD | Funkcja |
|---|---|---|
| 1 | `bpm shu ch ssv` | tempo, shuffle wzorca, kanał MIDI, wygaszacz |
| 2 | `mtx mrx mrt flw` | filtry i routing MIDI, follow |
| 3 | `kcm cki cko trg` | kit razem z wzorcem, jacki zegara (PPQ), timing wyzwalania |
| 4 | `CPU ..% pk ..%`, `Qmax ... ovf ...` | obciążenie procesora |
| 5 | `scn` | kiedy wchodzi scena mute |

**Pliki**

| Funkcja | Gdzie |
|---|---|
| Zapis wzorca | trzymaj SAVE, naciśnij krok 16, **puść SAVE**, naciśnij krok z numerem wzorca |
| Zapis kitu, projektu | trzymaj SAVE, naciśnij krok 8 albo 11, puść, wybierz slot enkoderem; [dalej tak](#zapis-kitu-i-projektu) |
| Wczytanie kitu, drugiego kitu dla `mrp` | trzymaj LOAD, naciśnij krok 8 albo 9, puść, wybierz slot enkoderem, naciśnij enkoder |
| Zapisany wzorzec i kit od nowa | SHIFT + krok 13 |

Na co uważać:

- **Menu globalne na drugim ekranie?** Tak się otwiera, gdy strona głosu stoi na drugim (np. `slt`). Enkoder w lewo.
- **Głos 1** jest wybrany po włączeniu, więc już pierwsze kliknięcie otwiera jego rytm.
- **Nie używaj:** SHIFT + przycisk wyboru trzymane pół sekundy w trybie głosu i ruch gałki. To pozostałość z fw 1.x:
  zapisuje p-lock na innym kroku niż wybrany albo nie zapisuje nic.

## Granie na żywo

**Najważniejsze:** PERF, a gdy zrobi się za gęsto, BAR <. Gałki i klawisze są w [ściądze](#ściąga-granie-na-żywo), tutaj
jest tylko reszta.

- Do głosu wraca VOICE. Przycisk wyboru pokazuje tylko stronę głosu: kroki dalej grają rolki, fill i sceny, a BAR < i
  BAR > dalej prowadzą do domu. Żeby znów klikać uderzenia, naciśnij potem VOICE dwa razy.
- SHIFT + głos odcisza wszystkie głosy od 1 do niego.
- Enkoder idzie w kółko przez wszystkie dwanaście gałek: osiem z PLAY i cztery z rzędu tempa, `srt mrp rrt bpm`.
  `srt` to sample rate głosów, `mrp` przejście w drugi kit (wybierz go wcześniej: LOAD + krok 9), `rrt` tempo rolek. Z
  tych czterech do domu wraca tylko `mrp`.
- BAR < i BAR > oddają to, co grało, zanim gałki poszły do domu, razem z ostatnim ruchem. Co było w górze krócej niż
  takt, przepada: wraca ustawienie sprzed niego. `djf` nie wraca nigdy, bo filtr zamknięty na break zabrałby potem bit;
  `mrp` i freeze też nie. Pogłos, który kit ma na stałe, wybrzmiewa po swojemu. Czterotakty liczą się od START.
- `bpm` do końca w lewo to `EXT` i `MID`: LXR czeka na [zegar z zewnątrz](#zegar-z-zewnątrz) i groove staje.

### Tło: `voi col mov gat snd`

- `voi` to ciemna przestrzeń za bitem, zrobiona z samego bitu. Stoi w niej cichy, nieruchomy akord w tonacji Twojej
  stopy. Miks zostaje cały z przodu. Stopa chowa tło, a między stopami podnosi się ono z powrotem. Gałka idzie równo,
  1 dB na pięć kroków: w środku jest tyle tła, ile w 0.14 na 25, a 127 to bardzo dużo, zapas na break albo finał.
- `col` zmienia barwę, a głośność prawie nie. W lewo zostaje piwnica z samym dołem, w środku ciemny pokój, w prawo jasne
  powietrze, na jasnym kicie do 5 dB głośniejsze. Od barwy zależy też, jakie dźwięki siedzą w `snd`: ciemno to niski
  pomruk, jaśniej dalekie tony, na końcu stal.
- `mov`: tło powoli jaśnieje do ostatnich taktów szesnastki i schodzi przez sześć pierwszych następnej, za każdym razem
  inaczej wysoko. Lewa i prawa strona idą osobno. Szesnastka liczy się od START, a po breaku od taktu, w którym wraca
  stopa: wtedy schodzi w dwa takty.
- `gat`: na 0 tło stoi. Do 64 coraz mocniej ugina się na każdej ćwierćnucie, jak spięte ze stopą, także gdy stopy nie ma.
  Od 64 do 127 zostaje z niego samo uderzenie na offbeacie, a `snd` tnie się w pętli trzech szesnastek. Głośność całego
  tła prawie się nie zmienia. Rytmu nie rusza.
- `snd`: akord wychodzi z tła do przodu, a w nim podnoszą się i znikają cztery dalekie dźwięki nastrojone do stopy. Każdy
  kit ma własny układ. Co 16 taktów jest inny, a po każdym START idzie od początku tak samo. Grają tylko, gdy gra
  sekwencer. Bez `voi` działa też: wpuszcza wtedy do przestrzeni odrobinę bitu, bo z niego jest akord.
- **Bez stopy** (wyciszona, fader na dole albo nie ma jej we wzorcu) tło rośnie i jaśnieje: prawie całe w pierwszym
  takcie, reszta do czwartego. Na niektórych kitach z głośnym własnym pogłosem robi się przy tym cichsze. To, co
  wyciszysz, zostaje w nim jako ogon. Stopa wraca: tło od razu schodzi pod nią, a po dwóch taktach jest jak przedtem.
  Krótkie wybicie nie zaczyna ruchu `mov` od nowa, break od czterech taktów tak. Stopa co drugi takt to też rytm, tło
  się wtedy nie otwiera.
- **Zmiana wzorca, kitu albo projektu:** tło, które gra od co najmniej dwóch taktów, zostaje takie, jakie jest: ten sam
  akord, ta sama tonacja, podobna głośność, także przez wiele zmian z rzędu. Nowa stopa dalej je chowa, a wszystkie
  gałki tła działają, `snd` trochę słabiej. Nowy bit już do niego nie wchodzi, więc to, co wyciszysz, nie zostaje w nim
  jako ogon. Wyjątek: tło z czegoś o ponad 10 dB cichszego, na przykład z intra na samych hi-hatach, napełnia się od
  nowa, gdy wchodzi cały bit, w tej samej tonacji.
  - **Nowe, z tego, co gra teraz:** PERF, potem BAR < dwa razy. Płynnie: BAR >, a gdy gałki dojadą, jeszcze raz BAR >.
    Ręką: `voi` do 0 i z powrotem.
  - Dźwięki `snd`, które już w nim brzmią, zostają, także po skręceniu `snd` do zera. Znikają dopiero z nowym tłem.
  - STOP pozwala mu wybrzmieć, a po START powstaje nowe.
  - Kit z własnym pogłosem (`lvl` powyżej 0, tak ma dziewięć z dwunastu kitów LICHOMAT) bierze przestrzeń dla siebie: ze
    starego tła zostaje wtedy tonacja akordu i układ dźwięków `snd`, a głośność może skoczyć.
- `voi` gra pogłosem kitu, także przy `lvl` 0. `siz pre mod ton` kitu kształtują więc i to tło, a `dec` jest wtedy nie
  krótszy niż ok. 2 s przy małym `voi`, 4 s w środku i 8 s na końcu.

### `djf`, `dub`, `drt`

Biorą cały miks z obu wyjść stereo, więc nie potrzebują `out` `FX` ani slotu efektu.

- `djf`: w lewo dolnoprzepustowy, w prawo górnoprzepustowy ([liczby](#filtr-dj-djf-djr)). Echo i tło są za filtrem, więc
  grają dalej, gdy się zamyka. W środku gałka na chwilę się zatrzymuje, żeby łatwo trafić w 64.
- `dub`: po lewej ósemka z kropką, po prawej ósemka (poniżej 82 BPM oba czasy o połowę krótsze), bez dołu miksu. Im
  dalej w prawo, tym głośniej i szerzej. Od ok. 105 podtrzymuje się samo; niżej zawsze wygasa. Każde powtórzenie jest
  ciemniejsze. Hi-haty wchodzą do echa tym głośniej, im dalej w prawo jest `col`: gdy echo szumi, skręć `col` w lewo.
  Echo jest tak głośne jak to, co gra: gdy zostają same hi-haty, w dwa, trzy takty cichnie razem z nimi i wraca z
  resztą. Fadery działają przed echem: gdy ściszasz nimi cały miks, echo schodzi razem z nim, a to, co już w nim brzmi,
  wybrzmiewa po swojemu.
- `drt`: przester miksu z osobno prowadzonym dołem. Głośność prawie się nie zmienia.
- `djf` i `drt` działają na każdym wyjściu osobno. `dub` i tło wychodzą tylko na jednym: na tym, na którym gra miks (gdy
  grają oba, zwykle na 1).

### Gałki pod modulacją

`voi col snd dub djf` są też celami, tak jak parametry głosów.

- **LFO:** przycisk wyboru LFO naciśnięty dwa razy, `dst`. Na końcu listy każdego głosu stoją `VOI COL SND DUB DJF`.
  Głębokość to `mod` na pierwszym ekranie: przy 0 nic się nie dzieje. `snc` ma nowe `8B` i `16B`: osiem i szesnaście
  taktów liczonych od START. Taka fala zawsze idzie razem z frazą, także gdy w `rtg` stoi głos. Z `wav` `rnd` losuje
  tylko raz na frazę, więc prawie nic się nie rusza.
- **Velocity:** MOD, ekran `dst amt vol`, ta sama lista. Przy `amt` 0 nic się nie dzieje.
- **Krok (p-lock):** VOICE na stronie głosu, potem klikaj ten sam krok, aż LCD pokaże `dst val dst val`. Albo z ręki: na
  stronie głosu trzymaj krok co najmniej pół sekundy, naciśnij PERF (dla `snd` dwa razy) i kręć gałką. Wartość działa od
  tego uderzenia do następnego na tej ścieżce, najdłużej przez jedno jej okrążenie.
- **Nagrywanie:** w trakcie grania włącz REC i kręć jedną z tych pięciu gałek: ruch zapisuje się w uderzeniach wybranego
  głosu. `mov gat drt` się nie nagrywają.
- **MIDI:** [NRPN 119–122](#nrpn-i-cc).
- LFO i velocity chodzą w obie strony od miejsca, w którym stoi gałka. Przy `mod` (w velocity `amt`) do 64 fala zawraca
  najdalej na końcu gałki, powyżej coraz dłużej na nim stoi; `djf` poza środkiem stoi tam wcześniej. **Gałka na 0
  milczy**, cokolwiek ją moduluje, a podniesionej modulacja nigdy nie zamknie do końca. Gdy LFO i krok mają ten sam cel,
  wygrywa LFO.
- `djf` stoi w domu w środku, a nie na 0, więc jego LFO, velocity i kroki działają dalej także po BAR <.
- **Krok gra swoje także przy gałce na 0:** tak dasz jednemu uderzeniu własne `voi`, `snd` albo `dub`. BAR < ucisza i
  takie kroki. Wracają, gdy ruszysz tę gałkę, zmienisz wzorzec, naciśniesz START albo jeszcze raz BAR <.
- Gałki z PLAY nie zapisują się w kicie. LFO, velocity i p-locki z tymi celami zapisują się normalnie.

### Rolki, fill i sceny mute

- **Rolki** (kroki 1–7 to głosy 1–7): tempo `rrt` od wolnego `One 1/1 1/2 1/3 1/4 1/6 1/8 12 16 24 32`. Triole to
  `1/3 1/6 12 24`. Przy 120 BPM `32` to 62,5 ms, `24` to 83,3 ms.
  - Każde uderzenie rolki ma velocity 100, jak w oryginalnym firmware.
  - Idzie po krokach swojej ścieżki (z `tmp`), dostaje swing kroku i gra też na wyciszonych ścieżkach.
  - Uwaga: przy shuffle od ok. 95 rolka `32` gubi drugie uderzenie nieparzystych kroków.
- **Fill** (krok 8): kroki z warunkiem `Fil` grają, z `!Fl` milkną, od pierwszego kroku, który się jeszcze nie zaczął.
- **Sceny mute** (kroki 9–16): wycisz głosy, przytrzymaj COPY i naciśnij krok: scena zapamiętuje wyciszenia. Sam krok ją
  przywołuje, a jego dioda mruga, aż scena wejdzie. Pusta scena nic nie zmienia.
  - `scn` (menu globalne, piąte naciśnięcie): `bar` na następnym takcie (domyślnie), `stp` na następnym kroku. Po
    zatrzymaniu od razu. Wygrywa ostatnie przywołanie.
  - Scena czekająca w chwili STOP wchodzi po starcie i wygrywa z późniejszymi wyciszeniami. Zmiana projektu ją odrzuca.
  - Uderzenie przesunięte przed granicę sceny gra jeszcze po staremu. Sceny zapisują się z projektem, nie w autosave.

### Bezpiecznik

Efekt sam zniknął, bo zabrakło procesora. Skręć jeden z tych, które grają razem.

- Gdy bloki audio się spóźniają albo średnie obciążenie sięga 96 %, efekty znikają po kolei, aż reszta się zmieści:
  `voi` razem z `snd`, potem `drt`, na końcu `dub`. Gałka na LCD stoi dalej, a ekran tego nie zgłasza.
- Efekt wraca sam, najwcześniej po 2 s, gdy jest na niego miejsce. Gdy musi zniknąć znowu w ciągu 10 s, następnym razem
  czeka dwa razy dłużej. Skręcenie gałki do domu i z powrotem włącza go od nowa. Ile mocy zostało, pokazuje
  [strona CPU](#ustawienia-i-cpu).

## Rytm kanału

**Najważniejsze:** kliknij wybrany głos jeszcze raz. Enkoder w prawo idzie przez siedem ekranów.

- Przycisk innego głosu pokazuje od razu jego rytm.
- SHIFT + PERF też otwiera stronę rytmu i idzie po jej ekranach; ósme naciśnięcie wraca na pierwszy.
- Przycisk wyboru (OSC, FILTER, LFO…) przechodzi stąd na tę stronę brzmienia tego samego głosu.
- Ustawienia działają na wybrany głos w pokazanym wzorcu. Zapisz wzorzec, zanim go zmienisz.

### Gotowe rytmy (clave): `clv len dst`, `rot`

- `clv`: jeden z 20 rytmów, jeden takt powtarzany w całej ścieżce. Klasyczna clave to `s32` i `s23`. Gdy ścieżka gra
  dokładnie taki rytm, strona sama pokazuje jego nazwę (stopa na 1, 5, 9, 13 to `4x4`).
- **`---` przywraca własny rytm, ale tylko do pierwszej ręcznej zmiany kroku.** Potem własnym rytmem jest to, co gra.
  Tak samo po rotacji, kopiowaniu i generatorze. Stary wraca wtedy tylko z zapisu: SHIFT + krok 8 na PLAY.
- `len` 1–64: długość ścieżki. Gotowy rytm zostaje na swoich miejscach, `len` tylko go ucina.
- `dst` 0–`len`: ile uderzeń, rozłożonych równo na długości, pierwsze na kroku 1. Wyłącza gotowy rytm; `clv` o
  kliknięcie w lewo przywraca własny. Zmiana `len` rozkłada je od nowa.
- `rot` 0–15 (ekran 2): przesuwa gotowy rytm albo `dst` o tyle szesnastek później. Własny rytm przesuwa rotacja (niżej).
- **Głośność:** uderzenia gotowego rytmu i `dst` grają zawsze i mocno. Krok z velocity poniżej 64 dostaje 127, a każdy
  `prb` i warunek zmienia się w 100. `---` oddaje krokom ich poprzednie wartości, a `len` zostaje.
- Zapisują się zwykłe kroki i `len`. Zapamiętany własny rytm znika po zmianie wzorca.

| `clv` | W trybie edycji | Kroki | `clv` | W trybie edycji | Kroki |
|---|---|---|---|---|---|
| `4x4` | `four floor` | 1 5 9 13 | `s23` | `son 2-3` | 3 5 9 12 15 |
| `ofb` | `offbeat` | 3 7 11 15 | `r32` | `rumba 3-2` | 1 4 8 11 13 |
| `bck` | `backbeat` | 5 13 | `r23` | `rumba 2-3` | 3 5 9 12 16 |
| `o16` | `off 16ths` | 2 4 6 8 10 12 14 16 | `bos` | `bossa` | 1 4 7 11 14 |
| `gal` | `gallop` | 3 4 7 8 11 12 15 16 | `shi` | `shiko` | 1 5 7 11 13 |
| `rlb` | `rolling` | 2 3 4 6 7 8 10 11 12 14 15 16 | `suk` | `soukous` | 1 4 7 11 12 |
| `3o4` | `3 over 4` | 1 4 7 10 13 16 | `gah` | `gahu` | 1 4 7 11 15 |
| `tre` | `tresillo` | 1 4 7 9 12 15 | `sam` | `samba` | 1 3 5 7 8 10 12 14 15 |
| `cin` | `cinquillo` | 1 3 4 6 7 9 11 12 14 15 | `dem` | `dembow` | 4 7 12 15 |
| `s32` | `son 3-2` | 1 4 7 11 13 | `hrd` | `hard groove` | 3 6 8 11 14 |

### Rotacja, humanize, opóźnienie

- **SHIFT + krok 1** przesuwa całą ścieżkę o krok wcześniej (pierwszy krok idzie na koniec), **SHIFT + krok 2** o krok
  później. Z krokiem idzie wszystko: nuta, velocity, warunek, p-locki, shift i ratchet. Kroki za długością ścieżki
  zostają.
- `hmt` 0–8 ms: każdy krok przesuwa się losowo o ± do tylu ms. `hmv` 0–25 %: velocity zmienia się losowo o ± do tylu
  procent, najwyżej do 127.
- `dly` −15 … +30 ms: cała ścieżka gra stale wcześniej albo później. Rolki nie dostają humanize ani opóźnienia.

### Tempo ścieżki: `tmp`

`x2` na hihacie to 1/32, `3/2` to triolowe szesnastki, `3/4` z nutą co 4 kroki to 3 na 4 przeciw stopie.

- Wartości: `1/4 1/3 1/2 2/3 3/4 x1 4/3 3/2 x2 x3 x4`. Zmiana działa od następnego kroku ścieżki.
- Wszystkie ścieżki startują od kroku 1 przy START i przy zmianie wzorca, potem biegną swobodnie. Koniec wzorca wyznacza
  dalej najdłuższa ścieżka, liczona w zwykłych szesnastkach.
- Swing, shift, ratchety, diody kroków i nagrywanie idą po krokach ścieżki. Zegary na wyjściach się nie zmieniają.
- Uwaga: przy zmianie wzorca wolna ścieżka (`3/4` i mniej) gubi pierwsze uderzenie, gdy jest przesunięte o więcej niż
  szesnastkę wcześniej. Po Song Position Pointer ścieżka biegnie dalej na swojej siatce. Przykłady:
  [notatki 0.2](release-notes-v0.2.md).

### Szablony groove: `swg`, `tpl amt`

`swg` na ekranie 1 to swing jednej ścieżki, 100 to triola. Stopa zostaje prosto, hihaty dostają groove.

| `tpl` | Nazwa | Co robi |
|---|---|---|
| `swg` | `even swing` | co druga szesnastka +16 ticków; na 200 % triola |
| `lay`, `lyb` | `lay back`, `lay bar` | „e” +18, „a” +5 ticków; `lyb`: podobnie, każda pozycja taktu osobno |
| `rlx` | `relax bar` | luźniejszy takt, offbeaty też trochę później |
| `2bt` | `two beat` | ćwierćnuty 1 i 3 ze swingiem, 2 i 4 prawie prosto |
| `psh`, `drg` | `push off`, `drag off` | offbeat 4 ticki wcześniej; 6 ticków później |
| `us1`–`us4` | `user 1`–`user 4` | [własne szablony](#własne-szablony-sav-us1us4) |

- Szablon przesuwa szesnastki, a ćwierćnuty zostają na siatce. `amt` 0–200 % to jego siła, domyślnie 100. Tick to 1/96
  kroku, 1,30 ms przy 120 BPM.
- `swg` 0–100 to `amt` 0–200 %. Bez szablonu włącza `tpl` `swg`, a 0 go wyłącza. Z innym szablonem zmienia jego siłę.
- **Shuffle i szablon się sumują: z szablonami trzymaj `shu` na 0.** `mic` i szablon dodają się i kończą na 7/8 kroku.
- Szablon powtarza się co 16 kroków ścieżki, licząc od startu albo zmiany wzorca. Rolki nie biorą ani szablonu, ani
  `mic`. We wzorcu o nieparzystej długości szablon i shuffle mogą się rozjechać.
- Ścieżki 6 i 7 dzielą hihat i wygrywa ten, który uderza później. Daj obu ten sam szablon.
- Tabela przesunięć: [notatki 0.6](release-notes-v0.6.md). Co na którą ścieżkę: [przepisy](groove-recipes-v0.6.md).

### Szablony głośności: `vtp vdp`

**Najpierw włącz [`vol` głosu](#velocity-i-głośność-vol).** Bez niego szablon zmienia tylko MIDI out i modulację.

| `vtp` | W trybie edycji | dB na krokach 1–16 |
|---|---|---|
| `of8` | `offbeat 8th` | −10 −15 0 −14 −10 −14 0 −13 −10 −16 0 −14 −10 −15 0 −13 |
| `ful` | `full 16th` (gęste szesnastki) | −7 −15 0 −5 −7 −9 −1 −10 −7 −14 0 −7 −6 −10 −1 −10 |
| `dep` | `deep ghost` (głębokie ghosty) | −14 −12 0 −19 −14 −11 0 −19 −15 −12 0 −16 −13 −12 0 −21 |
| `qtr` | `quarters` (ćwierćnuty tuż pod offbeatem) | −5 −15 0 −20 −6 −17 0 −16 −5 −17 0 −15 −6 −17 −1 −16 |

- Szablon ścisza krok od jego własnej głośności. `vdp` 0–200 % mnoży dB, domyślnie 100. Krok na 127 z `of8` gra 40, 23,
  127, 25, …; na 200 % ghosty mają velocity 3–6. Więcej przykładów: [notatki 0.7](release-notes-v0.7.md).
- Działa raz na krok, przed `hmv`: ratchety dzielą tę samą głośność. Rolki grają bez szablonu głośności.
- **Nagrywaj z `vtp` `off`:** nagranie zapisuje zagraną velocity, a szablon gra na niej jeszcze raz.
- Przester ściska ghosty (do 3 dB głośniej). Gdy ścieżki 6 i 7 grają na tym samym kroku, słychać otwarty hihat.

### Własne szablony: `sav`, `us1`–`us4`

Ekran 4, enkoder na `sav`, naciśnij, przekręć na slot (`push: save`), naciśnij jeszcze raz.

- Zapisuje to, co grają kroki 1–16 wybranego głosu: timing (`mic` z `shf` i `tpl`, do ±84 ticków) i głośność (przez
  `vtp`, w dB poniżej najgłośniejszego kroku, do −42). Swing, `dly`, humanize i `tmp` się nie zapisują.
- `tpl` ma je za `drg`, `vtp` za `qtr`, więc nagranie jednego głosu gra na każdym innym. Każdy projekt ma swoje cztery.
- Krok wyłączony albo za długością zostawia 0 ticków i 0 dB. Ścieżka bez kroków opróżnia slot, a pusty szablon gra jak
  `off`. Ścieżka, która gra slot, do którego zapisujesz, bierze jego starą zawartość.
- Zapis idzie od razu na kartę i przetrwa wyłączenie, a do projektu trafia z zapisem projektu.
- **Przepis:** nagraj takt z `rqn` `off` na ścieżkę z `tpl` `off` i `vtp` `off`, zapisz go w `us1`, a na hihatach i
  perkusji ustaw `tpl` `us1` i `vtp` `us1`. Jeśli nagrana ścieżka też ma grać przez `us1`, wyzeruj jej mikrotiming i
  wyrównaj głośność kroków, inaczej groove zagra na niej dwa razy.

### Generator wzorców

**Ekran 5 strony rytmu, gałka 1: wybierz `typ`. Po ręcznych poprawkach ustaw `typ` na `---`.** Generator wpisuje zwykłe
kroki do ścieżki wybranego głosu, zawsze 64 (4 takty). Poprawiasz je i zapisujesz jak każde inne.

- `typ`: `hat` ghosty hihatu, `sub` ghost kicki, `prc` perkusja, `rar` rzadkie uderzenia, `prp` rytm z innej ścieżki.
  `---` wyłącza generator, a kroki zostają.
- `sty` to styl, `den` ile uderzeń, `lev` jak głośno grają ghosty, `sed` inny wariant tego samego.
- Każda zmiana parametru od razu pisze ścieżkę od nowa i kasuje ręczne poprawki.
- **`und` cofa tę jedną ścieżkę** do ostatniego zapisu wzorca: ekran 6, enkoder na `und`, naciśnij, przekręć o
  kliknięcie (`push: undo`), naciśnij. Działa na wzorcu, który gra; inaczej LCD pokazuje `not playing`.
- Gdy pisze ghosty, włącza `vol` głosu. `vol` należy do kitu: zapisz też kit.
- Ustawienia generatora znikają po wyłączeniu LXR. Zapisane kroki zostają.
- Wszystkie parametry i style: [generator w szczegółach](praca-z-lichomat.md#generator-w-szczegółach).

## Krok

**Najważniejsze:** VOICE na stronie głosu, potem krok. Ten sam krok jeszcze raz pokazuje następny z trzech ekranów:
`vel nte prb sld`, `flm shf mic`, p-locki (`dst val`).

- Klikaj ten sam krok, aż zobaczysz właściwy ekran: pierwszy bywa inny, zwłaszcza po włączeniu.
- `shf -7` i `mic -84` znaczą, że żaden krok nie jest jeszcze wybrany. Naciśnij krok.
- Ze strony rytmu naciśnij VOICE dwa razy: najpierw wraca głos, potem otwiera się krok.
- `flm` to ratchet, `prb` do 100 to prawdopodobieństwo.

### Mikrotiming: `mic`

- Gałka 3 na ekranie `flm shf mic`: 0 to siatka, minus wcześniej, plus później. Zakres ±84 ticków, 7/8 kroku w każdą
  stronę. Tick to 1,30 ms przy 120 BPM i 1,10 ms przy 142; w trybie edycji widać też ms.
- `shf` to zgrubny widok `mic`: jedna jednostka to 12 ticków. Edycja `shf` zachowuje część drobną.
- Przy +84 gra i ten krok, i następny. Krok, który swing albo `dly` przesuną za następne uderzenie, milknie.
- **Zerowanie całej ścieżki:** trzymaj SHIFT, naciśnij COPY, enkoder na ostatni cel (`clear [micro]?`), naciśnij
  enkoder, puść SHIFT. Puszczenie SHIFT wcześniej anuluje. Flamy i szablony zostają. To edycja wzorca: zapisz wzorzec.

### Warunki: `prb` za 100

Kręć `prb` dalej: `1:2 2:2 1:3 2:3 3:3 1:4 2:4 3:4 4:4 Fil !Fl 1st !1s Pre !Pr`.

- `A:B`: krok gra w pętli A z każdych B pętli ścieżki, liczonych od START i od zmiany wzorca. `1:2` to pętle 1, 3, 5…
- `1st`: tylko pierwsza pętla. `!1s`: wszystkie poza nią. `Fil`: tylko w trybie fill. `!Fl`: tylko poza nim.
- `Pre`: gra, gdy zagrał ostatni krok z warunkiem na tej ścieżce; `!Pr`: gdy nie zagrał. Liczą się też kroki z `prb`
  poniżej 100. Po START stan to „nie zagrał”.

### Slide: `sld`, `slt`

- `sld` `on` na kroku i `slt` większe od 0 (OSC, drugi ekran). Tylko Drum 1–3.
- Krok wyzwala się normalnie, ale wysokość jedzie od poprzedniej nuty głosu, jak w 303. `slt` 0–127 × 4 ms należy do
  kitu. Kity sprzed 0.3 mogą mieć tam przypadkowe wartości. Rolki i MIDI out nie mają slide.

### Nagrywanie: `rqn`

- SHIFT + REC. `rqn` `off` (domyślne): nagranie gra tak, jak było zagrane, bo przesunięcie idzie w `mic` najbliższego
  kroku. `on`: na siatkę. `trk` to ścieżka automatyki z 1.7.
- Przesunięcie liczy się od groove ścieżki (swing, szablon, `dly`). Zmiana szablonu po nagraniu przesuwa nagrane nuty.
- Nowa nuta zastępuje nutę, velocity, `prb` i timing kroku; flam i p-locki zostają.
- Dokładność i rzadkie wyjątki: [notatki 0.6](release-notes-v0.6.md).

## Brzmienie i efekty

**Najważniejsze:** SHIFT + krok 15: slot efektu, drugi raz pogłos, trzeci raz `dck ddp djf djr`. Głos wchodzi na szynę
FX przez `out` `FX`: MIX, drugi ekran.

### Pogłos

- Podnieś `lvl` (0 to wyłączony, wtedy nie zużywa CPU, chyba że gra `voi`). Stoi za slotem efektu, więc echa delaya też
  się pogłosują. Stereo, liczony w połowie częstotliwości próbkowania.
- `siz` wielkość sali. `dec` wybrzmienie od 0,3 s (0) do 19,2 s (127). `pre` predelay 2–92 ms. `mod` wolny ruch ogona.
- `ton`: 0 ciemny (dolnoprzepustowy ok. 1,5 kHz), 64 płasko, 127 bez dołu (górnoprzepustowy ok. 400 Hz).
- `voi` z ekranu PLAY używa tego samego pogłosu, także przy `lvl` 0. `siz pre mod ton` kitu kształtują więc i tę
  przestrzeń, a `dec` obu jest wtedy nie krótszy niż 2 do 8 s, zależnie od `voi`.
- Przepisy na kity z pogłosem, freeze, rumble i delayem: [kity 0.4](kit-recipes-v0.4.md).

### Freeze

- Włączasz i wyłączasz go w `frz` na podstronie pogłosu.
- Ogon trzyma się bez końca (traci ok. 0,3 dB na minutę). Nowe uderzenia nie wchodzą do niego, słychać je na sucho.
- BAR < i BAR > na PLAY go wyłączają. Wczytanie kitu i `mrp` nie. Kit zapisuje się z `frz` `off`.

### Rumble: `dck ddp`

- Stopa na `out` `FX`, ciemny pogłos, `dck` `dr1`: ogon puchnie między uderzeniami i chowa się pod nimi.
- `dck` wybiera głos, który przycisza pogłos: `off dr1 dr2 dr3 snr cym hat`. `ddp` 0–127 to głębokość.

### Delay: `syn`

- `syn` na podstronie pogłosu ustawia delay ze slotu w tempie: `off 16t 16 8t 16d 8 4t 8d 4 4d` (t triola, d z kropką).
  Idzie też za zegarem MIDI. Gdy nie jest `off`, `tim` i `rng` nie działają.
- Za długi czas dzieli się na pół. Zwykły delay bierze `4` od 81 BPM i `4d` od 122, ping-pong `8d` od 122, `4t` od 109,
  `4` od 163. `4d` przy 120 BPM gra więc jak `8d`.
- `Pp` (ping-pong) gra znowu dokładnie jak w 1.7. Za nim na liście jest `LR`: przerzuca z boku na bok także echa głosów z
  centrum, pierwsze w prawo, drugie w lewo. W 0.6–0.13 tak grało samo `Pp`, więc kity z ping-pongiem brzmiały inaczej niż w
  1.7. Kit zapisany na tych wersjach, którego echo ma skakać jak wtedy, przestaw na `LR`.
- Głosy z `out` `FX` wchodzą w niego w całości.

### Filtr DJ: `djf djr`

- Stoi na wyjściach stereo 1 i 2, za szyną FX, a przed `drt`, `dub` i `voi`. `djf` 0–62 dolnoprzepustowy (110
  Hz–16 kHz), 63–65 płasko, 66–127 górnoprzepustowy (16 Hz–5 kHz).
- Dół stopy zostaje nawet na 0. Rezonans jest największy w trzech czwartych drogi, a im dalej od środka, tym mocniej
  miks jest w filtr wpychany. `djr` 0–127 mnoży rezonans przez 1 do 2,5.
- Wczytanie kitu i morph nie ruszają `djf`, a kit zapisuje się z 64. `djr` należy do kitu.
- `djf` jest celem LFO, velocity i kroków ([gałki pod modulacją](#gałki-pod-modulacją)). `djr lvl frz dec` nie: mają
  tylko menu i [NRPN](#nrpn-i-cc).

### Velocity i głośność: `vol`

- MOD, ekran `dst amt vol`, `vol` na `on`. Dopiero wtedy ghosty są ciche; z `off` każde uderzenie gra tak samo.
- To drugi ekran dla głosów 1–4, pierwszy dla talerza i hihatów. Oba hihaty dzielą jeden przełącznik. Należy do kitu.

## MIDI i zegar

**Najważniejsze:** nuty wychodzą na MIDI z groove, zegary prosto. `bpm` do końca w lewo: LXR idzie za obcym zegarem.

### Zegar z zewnątrz

1. SHIFT + krok 12, `bpm` do końca w lewo: `EXT`, czyli jack clock in. Odrobinę w prawo: `MID`, czyli MIDI (DIN i USB).
2. Tylko jack: SHIFT + krok 12 jeszcze dwa razy i `cki` na 4 albo 24 PPQ, tyle, ile wysyła zegar.
3. `MID`: start przychodzi z MIDI. `EXT`: naciśnij START na LXR, ruszy z impulsami.
4. Zapisz projekt, inaczej po wyłączeniu wraca stare ustawienie.

Z powrotem: `bpm` na 2 albo więcej. Drobiazgi:

- Lokalny start czeka na następną szesnastkę zegara. LXR nie wysyła wtedy własnego Start, Stop ani Continue.
- Song Position Pointer działa, gdy LXR stoi, też w piosence. Continue wznawia tam, gdzie granie stanęło.
- W `smp` gra stałe 2,90 ms za zegarem. Z zegarem z komputera zmierzone tempo może odejść do 2,8 % przy buforze audio
  1024; mniejszy bufor pomaga.

### Jacki zegara: `cki cko`

- Swingowany zegar 4 PPQ gra prosto: użyj shuffle LXR. Gdy zegar stanie bez resetu, gra jeden krok więcej niż impulsów.
- Reset działa jak bramka: wysoki stan zatrzymuje i wraca na start, niski startuje z następnym impulsem. W `EXT` MIDI
  Start też startuje z następnym impulsem.
- Clock out (`cko`) na 2 PPQ działa też w trybach slave. Przy zegarze wewnętrznym MIDI clock out biegnie też, gdy LXR
  stoi.
- Uwaga: podwójne wyzwolenia albo zgubiony impuls przy skoku tempa mogą na kilka impulsów rozjechać tempo.

### Tempo, shuffle i `trg`

- Tempo jest dokładne do 0,01 % (fw 1.7 grał do 0,4 % za szybko).
- Shuffle (`shu`) przesuwa cały krok, razem z ratchetami i `shf`, więc takie wzorce brzmią inaczej niż w 1.7. Należy do
  wzorca: ustaw go po wyborze wzorca i zapisz wzorzec. Nowszy krok ścieżki ucina ratchet, który przelewa się z
  poprzedniego.
- `trg`: zostaw `smp`. Każdy głos startuje wtedy zawsze 2,90 ms po swoim zdarzeniu, więc offset w DAW ustawiasz raz.
  `blk` to stary timing (1,45–2,9 ms), do porównania i jako zapas CPU. Szczegóły: [notatki 0.5](release-notes-v0.5.md).

### MIDI out

- Note On i Note Off wychodzą w czasie przesuniętego uderzenia: z `shf`, `mic`, swingiem, szablonem, `dly` i humanize.
  Zegar MIDI, jack clock out i diody zostają na siatce. Velocity idzie z szablonem głośności, także przy `vol` `off`.
- Każde uderzenie ma jedną Note On i jedną Note Off. Wyciszenie ścieżki gasi jej nutę. Nuta przychodząca, która gra
  głos, ma jedno echo na MIDI out.

### NRPN i CC

- NRPN (CC 99 = 0, CC 98 = numer, CC 6 = wartość): 96 `djf`, 97 `djr`, 98 `lvl`, 99 `frz` (0 wyłącza, 1–127 włącza), 116
  `dec`, 119 `voi`, 120 `col`, 121 `snd`, 122 `dub`.
- W 1.7 i do 0.13 NRPN 119 ustawiał tempo rolek; teraz jest na PLAY (`rrt`).
- Reszta nowych ustawień jest tylko w menu i na przyciskach: bez CC i NRPN.
- Bank Select (CC 0) 64–127 jest ignorowany. Przez USB LXR przedstawia się dalej jako `Sonic Potions USB MIDI`.

## Ustawienia i CPU

**Najważniejsze:** SHIFT + krok 12, każde następne naciśnięcie idzie o ekran dalej; po `scn` wraca pierwszy.

- `bpm`, `trg`, `rqn`, `scn` i reszta ustawień globalnych zapisują się tylko z [projektem](#zapis-kitu-i-projektu).
- **Strona CPU:** SHIFT + krok 12, aż pojawi się `CPU ..% pk ..%`. `CPU` to średnie obciążenie w ostatniej sekundzie,
  `pk` najcięższy blok audio w tej sekundzie, w procentach czasu bloku (1,45 ms). `Qmax` i `ovf` są do zgłaszania
  błędów.
- Z 0.12 na sprawdzonym LXR było `CPU` 70 i `pk` 92 przy wszystkich efektach na maksimum. 0.15 na LXR jeszcze nie
  zmierzono, a symulator daje, zależnie od kitu (na urządzeniu bywa o kilka więcej):

  | Gałki | `CPU` | `pk` |
  |---|---|---|
  | wszystkie w domu | 36–41 | 47–53 |
  | gotowe tło z BAR <: `voi` 64, `snd` 28, `mov` 40 | 55–60 | 67–74 |
  | siedem na 127, `djf` w środku | 67–72 | 79–86 |
  | wszystkie osiem | 72–77 | 84–91 |

- Gdy `CPU` zostaje powyżej 80, ustaw najpierw `djf` na 64, potem skręć `drt`.

## Pliki

**Najważniejsze:** zapisz wzorzec, zanim go zmienisz: niezapisane edycje znikają. Po generatorze zapisz też kit.

### Zapis kitu i projektu

1. Trzymaj SAVE, naciśnij krok 8 (kit) albo 11 (projekt), puść SAVE.
2. Wybierz slot enkoderem. Pierwszy pokazany to zwykle ten, który gra, a po oglądaniu kitów na LOAD ostatnio oglądany.
   Żeby żadnego nie nadpisać, wybierz pusty.
3. Naciśnij enkoder:
   - **Zajęty slot** pyta `Edit Name? [y/N]`. Naciśnij jeszcze raz: nowy zapis zastępuje stary, nazwa zostaje.
   - **Pusty slot** pokazuje nazwę. Przekręć w prawo do `>ok` i naciśnij.
4. Po zapisie kitu LCD pokazuje `success!`.

**Najpierw kit we własnym slocie, potem projekt.** Zapis projektu wkłada też dźwięk, który gra, do slotu kitu pokazanego
ostatnio na LOAD albo SAVE. Jeśli ten kit był tylko oglądany, przepada. Tak samo robi 1.7; w 1.8 to poprawiono, tu
jeszcze nie.

### Co się gdzie zapisuje

| Gdzie | Co |
|---|---|
| Wzorzec | kroki z warunkami, `sld` i `mic`, `len`, `shu`, `tmp hmt hmv dly`, `tpl amt` (więc i `swg`), `vtp vdp` |
| Kit | brzmienie głosów, slot efektu, pogłos, rumble, `syn`, `djr`, `slt`, przełącznik `vol` |
| Projekt | sceny mute, własne szablony (`USERTPL.LCH`), ustawienia globalne: `bpm`, `trg`, `rqn`, `scn` |
| Nigdzie | gałki z PLAY (`djf` w kicie to zawsze 64), freeze, bieżące wyciszenia, ustawienia generatora |

- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, jak w oryginalnym firmware. Zapisuj, gdy LXR stoi.
- Pełna karta: LCD pokazuje `SD Card error:` i `Card full!`. Własne szablony czekają wtedy w `/tmp`.

### Zgodność z 1.7

Pliki chodzą w obie strony bez błędów, ale zapis w 1.7 traci to, czego 1.7 nie zna. Oficjalne 1.8 z grudnia 2026 czyta
i zapisuje pliki tak samo (porównany kod, bez próby na LXR). Czego z 1.8 tu jeszcze nie ma, po angielsku:
[changes.md](changes.md#the-official-firmware-18).

- **Pliki z 1.7 w LICHOMAT** grają jak w 1.7: humanize i `dly` 0, `mic` równe `shf`, szablony `off`, pogłos wyłączony.
- **Pliki z LICHOMAT w 1.7:** kroki z warunkiem grają w każdej pętli, jak `prb` 100, także te z generatora. Nie ma
  slide, własnych temp, humanize, `dly`, szablonów (więc i `swg`), scen, pogłosu ani filtra DJ. Z mikrotimingu zostaje
  zgrubne `shf`, a delay z `syn` gra wolny czas `tim`/`rng`.
- **Zapis w 1.7** kasuje te ustawienia, razem z własnymi szablonami projektu. `slt` przetrwa. Nie ruszaj tam `prb`
  kroków z warunkiem albo `sld`: edytor zdejmie znacznik.
- Starsze wersje LICHOMAT, rozmiary plików i lista poprawionych błędów 1.7, po angielsku:
  [changes.md](changes.md#files-in-older-firmware).

## Linki

- Notatki do wydania: [0.1](release-notes-v0.1.md) (po angielsku), [0.2](release-notes-v0.2.md),
  [0.3](release-notes-v0.3.md), [0.4](release-notes-v0.4.md), [0.5](release-notes-v0.5.md),
  [0.6](release-notes-v0.6.md), [0.7](release-notes-v0.7.md), [0.8](release-notes-v0.8.md),
  [0.9](release-notes-v0.9.md), [0.12](release-notes-v0.12.md), [0.14](release-notes-v0.14.md),
  [0.15](release-notes-v0.15.md). Wersji 0.10, 0.11 i 0.13 nie wydano. Po angielsku, wersja po wersji:
  [changes.md](changes.md).
- Przepisy: [groove](groove-recipes-v0.6.md), [kity z pogłosem](kit-recipes-v0.4.md), [klik](kit-recipes-v0.5.md).
- Sprawdzenia na urządzeniu: [lista](hardware-checklist.md) (0.15: U68–U70), [plan sesji](test-session-v0.6.md).
