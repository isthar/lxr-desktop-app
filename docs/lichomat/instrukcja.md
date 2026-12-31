# LICHOMAT 0.13: instrukcja

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02, zbudowany na fw 1.7. Erica Synths go nie robi, nie zatwierdza
i nie wspiera.

- Instalacja i droga z powrotem: [Instalacja i powrót do 1.7](#instalacja-i-powrót-do-17).
- Pierwszy groove krok po kroku: [praca z LICHOMAT](praca-z-lichomat.md).
- **Stan:** 0.12 grał na jednym LXR-02, 0.13 jeszcze na żadnym; [lista sprawdzeń](hardware-checklist.md) jest otwarta.

## Ściąga: granie na żywo

### Cofnij (undo)

**Naciśnij PERF (drugi przycisk trybu). Potem trzymaj SHIFT i naciśnij krok:**

| SHIFT + | Co się cofa | Kiedy |
|---|---|---|
| **krok 5** | wszystkie efekty i scatter: wyłączone; kroki wzorca zostają | od razu |
| **krok 7** | to samo, ale płynnie: gałki jadą same | na początku frazy; drugie naciśnięcie: na najbliższym takcie |
| **krok 8** | to samo co krok 5 i kroki wzorca: wracają do ostatniego zapisu | od razu |
| **krok 13** | cały zapisany wzorzec i kit; efekty zostają | kit od razu, wzorzec na swoim końcu |

- **Nie pamiętasz kroku?** Trzymaj samo SHIFT: kroki 1–8 świecą, a po chwili LCD mówi, co robią:
  `5home 6land 7morph 8undo`, po 2 sekundach `1void 2kick 3freeze 4throw`. Mrugają 5 i 7? Jest co cofać.
- **Przed graniem zapisz wzorzec:** trzymaj SAVE, naciśnij krok 16, **puść SAVE**, naciśnij krok z numerem wzorca
  (`Current` na LCD). LCD pokaże `success!`. Potem PERF wraca na PLAY.
- Kroki 8 i 13 kasują to, co niezapisane. Tego nie da się cofnąć.
- Kroki 5, 7 i 8 nie ruszają `bpm rrt mrp srt vkd`, wyciszeń, swingu, tempa ścieżek ani szablonów.
- Na PLAY SHIFT + głos 7 odcisza wszystkie głosy.

### Ekrany PLAY

**Naciśnij PERF** (to nie jest przycisk startu): otwiera się ekran 1. Każde następne naciśnięcie pokazuje następny.

![Ekran PLAY 1 w emulatorze: djf, dub, voi i drt; na LXR-02 LCD pokazuje to samo](img/emu-play.png)

Głosy: 1–3 bębny (`drum`), 4 werbel, 5 clap i talerz, 6 hi-hat zamknięty, 7 hi-hat otwarty.

| Ekran | Gałka | Co słychać | Zakres |
|---|---|---|---|
| 1 | `djf` | filtr: w lewo zostaje dół, w prawo góra | 64 to nic |
| 1 | `dub` | echo w tempie, bez dołu miksu | od ok. 95 podtrzymuje się samo |
| 1 | `voi` | ciemna przestrzeń za bitem, chowa się pod stopą | do ok. 40 bardzo cicho, najwięcej od 64 do 100 |
| 1 | `drt` | brud na całym miksie, dół osobno | 0 to nic |
| 2 | `gst` | dogęszcza: najpierw hi-hat w każdej ćwiartce | od 9 także werbel i perkusja |
| 2 | `rol` | trzydziestodwójki na końcu ćwiartek | od 9 rozpęd werbla w jedynkę |
| 2 | `tri` | perkusja przechodzi na trzy przeciw czterem | od 25 także hi-hat |
| 2 | `gap` | dziury: zjada każdą ćwiartkę od końca | werbel od 73, stopa od 85 |
| 3 | `bpm` | tempo | nie do końca w lewo: `MID` i `EXT` czekają na zegar z zewnątrz, groove staje |
| 3 | `rrt` | tempo rolek z kroków 1–7 | domyślnie `16`, najszybciej `32` |
| 3 | `wrp` | blisko środka phaser, dalej metal | 64 to nic |
| 3 | `mrp` | przejście w drugi kit | 0 to Twój kit; drugi wybierz wcześniej: LOAD + krok 9 |
| 4 | `srt` | sample rate głosów, w lewo coraz brudniej | 127 to czysto |
| 4 | `vkd` | rodzaj `voi`, to samo co SHIFT + krok 1 | `rom scr met roa`, po włączeniu `rom` |

### Rodzaje `voi`: SHIFT + krok 1

Podnieś `voi` do ok. 90. Każde SHIFT + krok 1 włącza następny rodzaj, a LCD pokazuje nazwę. Głośność zostaje podobna.

| LCD | Rodzaj | Co słychać |
|---|---|---|
| `void: room` | pokój | ciemna przestrzeń, ta sama co w 0.12 |
| `void: screech` | skrzek | po uderzeniach odzywa się wycie: skacze w górę albo w dół i wraca |
| `void: metal` | metal | ciemny, rozstrojony metal, z każdym uderzeniem na innym tonie |
| `void: roar` | ryk | pokój rwany na warkot, który narasta do następnej stopy |

### Ruchy

| Na PLAY | Co robi |
|---|---|
| SHIFT + **krok 2**, trzymany | stopa pod palcem: milknie od następnej szesnastki, reszta gra dalej. **Puść chwilę przed jedynką:** wraca na jedynce. Puszczona tuż po niej, w pierwszej szesnastce taktu, wraca na drugiej ćwierćnucie, a później dopiero na następnej jedynce |
| SHIFT + **krok 4**, trzymany | rzut w echo: dopóki trzymasz, w echo wchodzi wszystko, co gra, bez dołu. Puść, echo wybrzmiewa |
| SHIFT + **krok 6**, trzymany | build-up: 2–4 takty, stopa znika, werble się zagęszczają. **Puść przed ostatnią ćwierćnutą taktu:** na jedynce wraca cały wzorzec, efekty i scatter są wyłączone. Puszczony później wraca takt dalej |
| SHIFT + **krok 3** | freeze: zamraża ogon pogłosu; drugie naciśnięcie wyłącza |
| głos | wycisza i odcisza |
| krok 1–7, trzymany | rolka na tym głosie |
| krok 8, trzymany | fill |
| krok 9–16 | scena mute; zapis: COPY + krok 9–16 |

- LCD potwierdza każde SHIFT + krok 1–8, np. `kick out` albo `home`, a krok 7 odlicza takty: `morph 4 bars`. Gałka
  przywraca nazwy. Kroki 2 i 6 działają tylko w trakcie grania, inaczej widać `not playing`.
- Efekt sam zniknął? Zabrakło mocy procesora. Skręć któryś z efektów, a wróci sam.
- Projekt zapisuj, gdy LXR stoi.

### Rytm kanału w skrócie

- Z PLAY wyjdź przyciskiem VOICE (pierwszy przycisk trybu). Kliknij głos, a gdy jest już wybrany, kliknij go jeszcze
  raz. Następne kliknięcie wraca do dźwięku.
- `clv` (clave): gotowy rytm, 20 sztuk. `---` przywraca Twój własny, ale **tylko dopóki nie klikniesz kroku**. Potem
  własny wraca już tylko z zapisu: SHIFT + krok 8 na PLAY.
- `len`: długość 1–64. `dst`: ile uderzeń, rozłożonych równo. `swg`: swing 0–100.
- Kroki 1–16 klikasz jak zwykle. Enkoder w prawo: `hmt hmv dly rot`, szablony, tempo ścieżki, generator.

## Spis treści

- [Cofnij (undo)](#cofnij-undo), [ekrany PLAY](#ekrany-play), [rodzaje `voi`](#rodzaje-voi-shift--krok-1),
  [ruchy](#ruchy), [rytm w skrócie](#rytm-kanału-w-skrócie)
- [Instalacja i powrót do 1.7](#instalacja-i-powrót-do-17)
- [Gdzie co jest](#gdzie-co-jest)
- [Granie na żywo](#granie-na-żywo): cofanie, build-up, efekty, scatter, rolki, fill, sceny, bezpiecznik
- [Rytm kanału](#rytm-kanału): gotowe rytmy, tempo ścieżki, szablony, [generator](#generator-wzorców)
- [Krok](#krok): mikrotiming, warunki, slide, nagrywanie
- [Brzmienie i efekty](#brzmienie-i-efekty): pogłos, freeze, rumble, delay, filtr DJ, velocity i głośność
- [MIDI i zegar](#midi-i-zegar): [zegar z zewnątrz](#zegar-z-zewnątrz); [ustawienia i CPU](#ustawienia-i-cpu)
- [Pliki](#pliki): zapis kitu, co się gdzie zapisuje, [zgodność z 1.7](#zgodność-z-17); [linki](#linki)

## Instalacja i powrót do 1.7

**Najpierw skopiuj całą kartę SD na komputer.**

1. Pobierz `LXR_V2_LICHOMAT_0.13.img`: na [stronie wydań](https://github.com/isthar/lxr-desktop-app/releases) znajdź
   0.13. Zawiera wszystko z wcześniejszych wersji, więc wystarczy jedna instalacja.
2. Skopiuj plik do głównego folderu karty, bez zmiany nazwy. Usuń stamtąd każdy inny `LXR*.img`: updater instaluje
   pierwszy, który znajdzie.
3. Wyłącz LXR i włóż kartę. Trzymaj przycisk enkodera i włącz LXR. Puść, gdy pojawi się `LXR Updater`.
4. Poczekaj na `Update OK!`. LXR uruchomi się sam i pokaże `LICHOMAT` i `v0.13 unofficial`.

**Ekran został ciemny?** Usuń z karty plik 0.13, skopiuj na nią poprzedni albo `LXR_V2_V1.7.img` i zainstaluj tak samo.
Komunikaty błędów updatera (np. karta w exFAT) wyjaśnia po angielsku [building.md](../building.md#troubleshooting).

**Powrót do 1.7:** usuń z karty `LXR_V2_LICHOMAT_0.13.img`, skopiuj na nią oficjalny `LXR_V2_V1.7.img` od Erica Synths i
zainstaluj go tak samo. Updater się nie zmienia. Kity, wzorce, projekty i piosenki zostają na karcie, a 1.7 wczytuje je
bez nowych ustawień: [zgodność z 1.7](#zgodność-z-17). Po angielsku:
[building.md](../building.md#going-back-to-the-official-firmware).

## Gdzie co jest

- **Przyciski trybu**, od lewej: VOICE, PERF, LOAD, SAVE. **Przyciski wyboru** 1–8: OSC, AEG, MOD, FM, CLICK, FILTER,
  LFO, MIX. Przycisk startu to tutaj START, a PLAY to cztery ekrany pod PERF.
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

**Najważniejsze:** PERF, potem SHIFT + krok 5: efekty i scatter są wyłączone. Gałki i klawisze są w
[ściądze](#ściąga-granie-na-żywo), tutaj jest tylko reszta.

- „Dom” to położenie gałek, w którym nic nie robią: 0, a dla `djf` i `wrp` 64. Tak stoją po włączeniu. Do domu wraca
  dziewięć gałek: `djf dub voi drt`, `gst rol tri gap` i `wrp`.
- Ekrany przełącza PERF albo enkoder. Do głosu wraca VOICE.
- Przycisk wyboru pokazuje tylko stronę głosu: kroki dalej grają rolki, fill i sceny. Żeby znów klikać uderzenia,
  naciśnij potem VOICE dwa razy.
- SHIFT + głos odcisza wszystkie głosy od 1 do niego.
- SHIFT można puścić, gdy krok jest już wciśnięty: kroki 2, 4 i 6 działają, dopóki trzymasz sam krok.
- SHIFT + kroki 1 i 2 nie obracają tu ścieżki, jak na innych stronach: to rodzaj `voi` i stopa pod palcem.
- **Stopa pod palcem** to głos 1. Krótkie naciśnięcie to cisza do najbliższej jedynki,
  a tuż przed jedynką (w ostatniej szesnastce) przez cały następny takt. Uderzenie, które już brzmi,
  wybrzmiewa do końca. Rolka stopy (krok 1) gra mimo to, a wyciszenia i sceny się nie zmieniają.

### Cofanie: szczegóły

- **Kroki 5, 7 i 8** wyłączają też freeze. Kroki 5 i 8 od razu ucinają ogony.
- **Krok 7, morf:** gałki lądują na początku frazy. Fraza to 4 takty liczone od startu, a do lądowania są zawsze co
  najmniej dwa takty.
  - Najpierw schodzą `drt`, `dub` i `wrp`, potem `voi`, `gst` i `tri`, na końcu `gap` i `rol`. Filtr otwiera się przez
    całą drogę. Gałka poruszona po drodze zostaje w ręce i nie wraca.
  - Im dalej były gałki, tym dłuższa dziura tuż przed lądowaniem: żadna, 2 albo 4 szesnastki.
  - Gdy wzorzec nie składa się z pełnych taktów, morf ląduje na jego początku. Gdy LXR stoi, trwa 2 s.
- **Krok 8:** kroki, mikrotiming i długość wszystkich ścieżek grającego wzorca wracają do ostatniego zapisu albo
  wczytania. Ustawienia ścieżek (`swg tpl amt`, `tmp`, `hmt hmv dly`, `vtp vdp`), sceny i kit zostają.
- **Krok 13** działa na każdej stronie, jak w 1.7, i przywraca też ustawienia ścieżek. Gdy LXR stoi, wzorzec wraca od
  razu.
- **Tylko jedna ścieżka?** Cofa ją `und` na szóstym ekranie strony rytmu: [generator](#generator-wzorców).

### Build-up i lądowanie: SHIFT + krok 6

- Działa tylko w trakcie grania. Stopa znika od następnej ćwierćnuty, a pierwszy takt gra dalej bez niej. W drugim głosy
  2 i 3 zapętlają trzy kroki, w trzecim głosy 2–4 dwa kroki, coraz głośniej. Od czwartego te trzy głosy dzielą się
  szesnastkami, bez hihatów.
- Ostatnie cztery szesnastki przed powrotem są puste, z jednym werblem na końcu.

### Efekty: `djf dub voi drt wrp`

Biorą cały miks z obu wyjść stereo, więc nie potrzebują `out` `FX` ani slotu efektu.

- `djf`: w lewo dolnoprzepustowy, w prawo górnoprzepustowy ([liczby](#filtr-dj-djf-djr)). Echo i przestrzeń są za
  filtrem, więc grają dalej, gdy się zamyka.
- `dub`: po lewej ósemka z kropką, po prawej ósemka (poniżej 82 BPM oba czasy o połowę krótsze). Od trzech czwartych
  gałki podtrzymuje się samo, ale zostaje pod miksem.
- `voi`: miks zostaje cały z przodu, za nim rośnie ciemny pogłos. Chowa się pod stopą i podnosi przed następną.
- `drt`: przester miksu z osobno prowadzonym dołem. Głośność prawie się nie zmienia.
- `wrp`: blisko środka powolny phaser bez końca, dalej metal. Przesuwa też każdą powtórkę echa `dub`: w lewo coraz
  niżej, w prawo coraz wyżej.
- **Rzut (SHIFT + krok 4)** działa też z `dub` na 0. Hi-hat na tym samym kroku też wpada w echo: chcesz sam clap, wycisz
  na chwilę resztę. Powtórki odchodzą coraz cieńsze i ciemniejsze.
- `djf` i `drt` działają na każdym wyjściu osobno. `dub`, `voi` i `wrp` wychodzą tylko na jednym: na tym, na którym gra
  miks (gdy grają oba, zwykle na 1).

### Scatter: `gst rol tri gap`

Każda gałka działa w każdym takcie, a pierwsza szesnastka taktu zostaje taka, jak zapisana.

- `gst`: werbel i perkusja dobijają szesnastkę przed swoim akcentem, dalej dochodzi reszta szesnastek.
- `rol`: im dalej, tym dłuższy rozpęd werbla. W czwartym takcie frazy jest dłuższy niż w innych.
- `tri`: perkusja gra co trzecią szesnastkę, jej inne uderzenia cichną. Stopa, głos 2 i werbel zostają.
- `gap`: ostatnie szesnastki ćwiartek najpierw cichną, potem znikają. Stopa znika tylko w drugiej połowie taktu.
- „Perkusja” to najpierw głosy 3 i 5. Dodane uderzenia grają głosy, które słychać: z krokami we wzorcu, nie wyciszone, z
  podniesionym faderem. Gdy brakuje werbla, hihatu albo perkusji, ich rolę bierze następny głos.
- Gałki można łączyć. Zmiana wchodzi od następnej szesnastki. STOP zostawia je tam, gdzie stały.
- Stopa nie dostaje dodatkowych uderzeń, a zabiera ją tylko `gap`.
- Dodane uderzenie gra dźwiękiem ostatniego zapisanego kroku ścieżki, z co najmniej 60 % jej zwykłej velocity.
- Scatter niczego nie wpisuje do wzorca. Omija ścieżki z własnym tempem (`tmp` inne niż `x1`), tak samo build-up.

### Rolki, fill i sceny mute

- **Rolki** (kroki 1–7 to głosy 1–7): tempo `rrt` od wolnego `One 1/1 1/2 1/3 1/4 1/6 1/8 12 16 24 32`. Triole to
  `1/3 1/6 12 24`. Przy 120 BPM `32` to 62,5 ms, `24` to 83,3 ms.
  - Trzymana rolka zaczyna ciszej (velocity 45), a po ćwierćnucie gra głośno (100).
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
  `voi`, `wrp`, `drt`, na końcu `dub`. Gałka na LCD stoi dalej, a ekran tego nie zgłasza.
- Efekt wraca sam, najwcześniej po 2 s, gdy jest na niego miejsce. Gdy musi zniknąć znowu w ciągu 10 s, następnym razem
  czeka dwa razy dłużej. Skręcenie gałki do domu i z powrotem włącza go od nowa. Ile mocy zostało, pokazuje
  [strona CPU](#ustawienia-i-cpu).

## Rytm kanału

**Najważniejsze:** kliknij wybrany głos jeszcze raz. Enkoder w prawo idzie przez siedem ekranów.

- Przycisk innego głosu pokazuje od razu jego rytm.
- SHIFT + PERF też otwiera stronę rytmu i idzie po jej ekranach; ósme naciśnięcie wraca na pierwszy.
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
  przestrzeń, a `dec` obu jest wtedy nie krótszy niż 1,2 s przy małym `voi` i 6 s przy 127.
- Przepisy na kity z pogłosem, freeze, rumble i delayem: [kity 0.4](kit-recipes-v0.4.md).

### Freeze

- SHIFT + krok 3 na ekranie PLAY włącza i wyłącza; przy trzymanym SHIFT dioda kroku 3 pokazuje stan. Także `frz` na
  podstronie pogłosu.
- Ogon trzyma się bez końca (traci ok. 0,3 dB na minutę). Nowe uderzenia nie wchodzą do niego, słychać je na sucho.
- SHIFT + krok 5, 7 i 8 oraz build-up go wyłączają. Wczytanie kitu i morph nie. Kit zapisuje się z `frz` `off`.

### Rumble: `dck ddp`

- Stopa na `out` `FX`, ciemny pogłos, `dck` `dr1`: ogon puchnie między uderzeniami i chowa się pod nimi.
- `dck` wybiera głos, który przycisza pogłos: `off dr1 dr2 dr3 snr cym hat`. `ddp` 0–127 to głębokość.

### Delay: `syn`

- `syn` na podstronie pogłosu ustawia delay ze slotu w tempie: `off 16t 16 8t 16d 8 4t 8d 4 4d` (t triola, d z kropką).
  Idzie też za zegarem MIDI. Gdy nie jest `off`, `tim` i `rng` nie działają.
- Za długi czas dzieli się na pół. Zwykły delay bierze `4` od 81 BPM i `4d` od 122, ping-pong `8d` od 122, `4t` od 109,
  `4` od 163. `4d` przy 120 BPM gra więc jak `8d`.
- `Pp` (ping-pong) przerzuca echa także dla głosów z centrum: pierwsze w prawo, drugie w lewo. Echa głosu
  spanoramowanego do końca są o 3 dB cichsze niż w 1.7.
- Głosy z `out` `FX` wchodzą w niego w całości. Rzut (SHIFT + krok 4) idzie w echo `dub`, nie w ten delay.

### Filtr DJ: `djf djr`

- Stoi na wyjściach stereo 1 i 2, za szyną FX, a przed `drt`, `wrp`, `dub` i `voi`. `djf` 0–62 dolnoprzepustowy (110
  Hz–16 kHz), 63–65 płasko, 66–127 górnoprzepustowy (16 Hz–5 kHz).
- Dół stopy zostaje nawet na 0. Rezonans jest największy w trzech czwartych drogi, a im dalej od środka, tym mocniej
  miks jest w filtr wpychany. `djr` 0–127 mnoży rezonans przez 1 do 2,5.
- Wczytanie kitu i morph nie ruszają `djf`, a kit zapisuje się z 64. `djr` należy do kitu.
- `djf djr lvl frz dec` nie mają LFO, velocity ani p-locków, tylko menu i [NRPN](#nrpn-i-cc).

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
  `dec`, 119 tempo rolek z listy `rrt`.
- Reszta nowych ustawień jest tylko w menu i na przyciskach: bez CC i NRPN.
- Bank Select (CC 0) 64–127 jest ignorowany. Przez USB LXR przedstawia się dalej jako `Sonic Potions USB MIDI`.

## Ustawienia i CPU

**Najważniejsze:** SHIFT + krok 12, każde następne naciśnięcie idzie o ekran dalej; po `scn` wraca pierwszy.

- `bpm`, `trg`, `rqn`, `scn` i reszta ustawień globalnych zapisują się tylko z [projektem](#zapis-kitu-i-projektu).
- **Strona CPU:** SHIFT + krok 12, aż pojawi się `CPU ..% pk ..%`. `CPU` to średnie obciążenie w ostatniej sekundzie,
  `pk` najcięższy blok audio w tej sekundzie, w procentach czasu bloku (1,45 ms). `Qmax` i `ovf` są do zgłaszania
  błędów.
- Z 0.12 na sprawdzonym LXR było `CPU` 70 i `pk` 92 przy `voi`, `dub`, `wrp` i `drt` na maksimum. W 0.13 `pk` powinien
  być niższy, a skrzek, metal i ryk biorą ok. 1,5 punktu więcej niż pokój: to z symulatora, na LXR jeszcze niezmierzone.

## Pliki

**Najważniejsze:** zapisz wzorzec, zanim go zmienisz: niezapisane edycje znikają. Po generatorze zapisz też kit.

### Zapis kitu i projektu

1. Trzymaj SAVE, naciśnij krok 8 (kit) albo 11 (projekt), puść SAVE.
2. Wybierz slot enkoderem. Pierwszy pokazany to zwykle ten, który gra: żeby go nie nadpisać, wybierz pusty.
3. Naciśnij enkoder:
   - **Zajęty slot** pyta `Edit Name? [y/N]`. Naciśnij jeszcze raz: nowy zapis zastępuje stary, nazwa zostaje.
   - **Pusty slot** pokazuje nazwę. Przekręć w prawo do `>ok` i naciśnij.
4. Po zapisie kitu LCD pokazuje `success!`.

### Co się gdzie zapisuje

| Gdzie | Co |
|---|---|
| Wzorzec | kroki z warunkami, `sld` i `mic`, `len`, `shu`, `tmp hmt hmv dly`, `tpl amt` (więc i `swg`), `vtp vdp` |
| Kit | brzmienie głosów, slot efektu, pogłos, rumble, `syn`, `djr`, `slt`, przełącznik `vol` |
| Projekt | sceny mute, własne szablony (`USERTPL.LCH`), ustawienia globalne: `bpm`, `trg`, `rqn`, `scn` |
| Nigdzie | gałki efektów i scatter (`djf` w kicie to zawsze 64), rodzaj `voi`, freeze, bieżące wyciszenia, ustawienia generatora |

- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, jak w oryginalnym firmware. Zapisuj, gdy LXR stoi.
- Pełna karta: LCD pokazuje `SD Card error:` i `Card full!`. Własne szablony czekają wtedy w `/tmp`.

### Zgodność z 1.7

Pliki chodzą w obie strony bez błędów, ale zapis w 1.7 traci to, czego 1.7 nie zna.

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
  [0.9](release-notes-v0.9.md), [0.12](release-notes-v0.12.md), [0.13](release-notes-v0.13.md). Wersji 0.10 i 0.11 nie
  wydano. Po angielsku, wersja po wersji: [changes.md](changes.md).
- Przepisy: [groove](groove-recipes-v0.6.md), [kity z pogłosem](kit-recipes-v0.4.md), [klik](kit-recipes-v0.5.md).
- Sprawdzenia na urządzeniu: [lista](hardware-checklist.md) (0.13: U57–U61), [plan sesji](test-session-v0.6.md).
