# LICHOMAT 0.13: praca z firmware w praktyce

LICHOMAT 0.13 zamienia LXR-02 w groovebox do minimal groove techno: długie, hipnotyczne groove'y z ghostami,
cichą perkusją i rzadkimi zdarzeniami w tle. Wszystko robisz na samym LXR. Ten plik prowadzi przez pierwszy groove
i granie na żywo. Klawisze na jednym ekranie, instalacja i pełny opis każdej funkcji są w
[instrukcji](instrukcja.md).

Skróty: „ekran 5” to `typ sty den lev`, „ekran 6” to `var not sed und`, „ekran 7” to `src shf` na stronie
rytmu (dawna strona ścieżki). Otwierasz ją tak: przytrzymaj SHIFT i naciśnij PERF, drugi przycisk trybu
(`clv len dst swg`); każde kolejne SHIFT + PERF idzie o ekran dalej, piąte naciśnięcie to ekran 5. Pierwszy ekran
otwiera też kliknięcie głosu, który jest już wybrany; jeszcze jedno wraca do dźwięku. Wartość zmieniasz gałką 1–4
danego ekranu albo enkoderem: przekręć na parametr, naciśnij (tryb edycji), przekręć, naciśnij.

## Groove w 5 minut

Założenia: wzorzec pusty, tempo wewnętrzne (BPM 128), `shu` 0, `trg` `smp`. Wszystkie ścieżki mają 16 kroków,
dopóki generator ich nie wydłuży.

1. **Kit.** Wczytaj kit ECHO (slot 52). Pliki kitu leżą w `kits/card/PROJ00/` (gałąź `main`); skopiuj je
   na kartę SD na komputerze (to jedyny krok z komputerem), potem wczytaj kit na LXR: trzymaj LOAD
   i naciśnij krok 8, puść, enkoderem wybierz slot, naciśnij enkoder. Najpierw usuń z tego folderu na karcie
   inne pliki `52-….SND`: przy dwóch plikach na jeden slot LXR bierze ten, który znajdzie pierwszy.
   Obok są FALA (riser i boom na granicach fraz), RYK (ryk tylko w pogłosie) i TLO (bed z rumble), sloty 53–55.
   Może być też dowolny kit, w którym Drum 2 jest strojony jak miękka stopa: ghost kicki zagrają na głosie 2.
   Na głosie 5 przyda się długi dźwięk (szum, riser).
2. **Stopa.** Głos 1 jest wybrany od włączenia; w trakcie pracy wybierz go przyciskiem. Naciśnij kroki 1, 5, 9
   i 13: świecą cztery diody. Naciśnij START: cztery uderzenia na takt. To samo daje strona rytmu: kliknij głos 1
   jeszcze raz i ustaw `clv` na `4x4`. Ta stopa jest też źródłem (`src` 1) dla generatora, który omija jej kroki.
3. **Hat ghosty, głos 6.** Wybierz głos 6, otwórz ekran 5 (`--- 0 0 0`). Na `typ` naciśnij, przekręć na
   `hat` (dolna linia `hat ghosts`), naciśnij. Ekran pokazuje `hat 1 7 -15`. Na stronie rytmu, na pierwszym
   takcie, świeci 12 z 16 kroków: offbeaty 3, 7, 11 i 15 to głośne uderzenia, reszta to ciche ghosty
   (velocity 16–25). Generator sam włącza `vol` tego głosu (velocity →
   głośność), inaczej ghosty grałyby pełną głośnością.
4. **Ghost kicki, głos 2.** Wybierz głos 2, ekran 5, `typ` `sub` (`ghost kick`, `sub 1 3 -8`). Świecą kroki 4,
   7, 12 i 15 w każdym takcie, nigdy 1, 5, 9 ani 13. Kroki 4 i 12 to miękkie ghosty (velocity 51), 7 i 15
   pełne. Style 1–8 zmieniasz na `sty`; w stylu 8 działa też `den`.
5. **Figura perkusji, głos 3.** Głos 3, `typ` `prc` (`prc 1 3 -13`). Dostajesz dwutaktową figurę: akcenty
   na synkopach i ciche ghosty o krok przed nimi. Takty 3–4 powtarzają 1–2.
6. **Rzadkie uderzenie, głos 5.** Głos 5, `typ` `rar` (`rar 1 2 0`). Świeci jeden krok: krok 1 taktu 4
   z warunkiem, który gra w takcie 8 i 16 frazy. Odczekaj do taktu 8: długi dźwięk wchodzi raz i milknie
   do taktu 16. Przy `den` 3 w takcie 16 dochodzi jąkanie (ratchet ×4 na krokach 9–12 taktu 4); `den` 4
   i więcej daje jąkanie także w takcie 8. `sty` 2 przenosi uderzenie na początek frazy.
7. **Opcjonalnie `prp`.** Na wolnym głosie (np. 4): `typ` `prp` (`prp 1 4 -15`), na ekranie 7 `src` 6 i `shf`
   +5. Głos 4 gra wtedy rytm hihatu przesunięty o 5 kroków, z jego velocity. To najprostszy sposób, żeby
   przenieść figurę na inny dźwięk.
8. **Przeglądanie wariantów.** Gdy `typ` nie jest `---`, każda zmiana parametru przelicza ścieżkę od razu,
   w trakcie grania, bez przerwy w dźwięku.
   - `sed` (ekran 6, gałka 3): to samo ziarno daje ten sam wzorzec, kręć i słuchaj wariantów. Zostaw to,
     co Ci gra.
   - `den` (ekran 5, gałka 2) i `lev` (gałka 4): ile ghostów i jak cicho. Zacznij od domyślnych (hat 7 / −15
     dB, sub 3 / −8 dB) i ściszaj albo dokładaj po jednym.
   - `var` (ekran 6, gałka 1): zmiana na końcu frazy. `var` +1 dokłada ghost, który gra tylko w taktach 5–8;
     −1 zabiera ghosty z taktów 5–8. Słychać to dopiero po 4 albo 8 taktach.
9. **Własne akcenty, styl 0.** Jeśli chcesz sam zagrać głośne hity hihatu: ustaw `typ` na `---` (naciśnij,
   przekręć, naciśnij), na stronie kroku narysuj głos 6 na krokach 3, 7, 11 i 15 (velocity 127), wróć
   na ekran 5 i ustaw `typ` `hat`. Ekran pokaże `hat 0 7 -15`: styl 0, Twoje akcenty zostają, generator
   dokłada ghosty. `sed` dalej wraca do tego samego wzorca. To samo działa dla `prc`.
10. **Cofanie i ręczne poprawki.** `und` (ekran 6, enkoder na `und`): naciśnij, przekręć o jedno kliknięcie
    (dolna linia `push: undo`), naciśnij. Cofa ścieżkę do ostatniego zapisu wzorca i działa tylko na wzorcu,
    który gra. Gdy chcesz poprawić pojedyncze kroki ręką, najpierw ustaw `typ` na `---`: inaczej następna
    zmiana któregokolwiek parametru napisze ścieżkę od nowa i skasuje poprawki. Cofnięcie całego wzorca:
    PERF, potem SHIFT + krok 8.
11. **Tło: pogłos.** Wyślij głos na szynę FX: strona głosu, MIX (przycisk wyboru 8), drugi ekran, `out` `FX`.
    SHIFT + krok 15 dwa razy otwiera pogłos (`lvl siz dec ton`, drugi ekran `pre mod frz syn`); zacznij od
    `lvl` 100, `siz` 110, `dec` 105, `ton` 30, `pre` 10. Rzadkie uderzenia z głosu 5 najlepiej wchodzą
    w pogłos jako tło.
    - **Freeze:** PERF, potem SHIFT + krok 3: ogon trzyma się bez końca, nowe
      uderzenia słychać na sucho. Ten sam SHIFT + krok 3 wyłącza.
    - **Ducking przez stopę:** SHIFT + krok 15 trzeci raz (`dck ddp djf djr`). `dck` `dr1` (stopa), `ddp` 110:
      pogłos pompuje się w rytm stopy, ogon puchnie między uderzeniami i chowa się pod nimi.
12. **Groove: szablony na hihatach.** Głos 6, strona rytmu, ekran 3 (`tpl amt`): `tpl` `lay`, `amt` 100
    (przy `lay` za lekkim 110–130). Stopa zostaje `off`, `shu` 0, bo shuffle i szablon się sumują. Na głosie 7
    daj ten sam szablon, bo oba hihaty dzielą jeden głos. Ekran 4 (`vtp vdp`): generator już zniżył ghosty
    przez `lev`, a `vtp` ścisza je jeszcze raz, więc moja rada: zacznij od `vtp` `off` albo `vdp` 30–50 % i
    dostrój na słuch.
    Jeśli wystarczy równy swing, kręć `swg` na pierwszym ekranie: to ten sam szablon, osobno dla każdego głosu.
13. **Rytm z listy zamiast generatora.** Kliknij wybrany głos jeszcze raz i kręć `clv` (np. perkusja na `tre`,
    `s32` albo `hrd`). `len` ucina go do 1–64 kroków, `dst` zamiast niego rozkłada równo podaną liczbę uderzeń.
    Kroki klikasz normalnie, także na wierzchu. `---` przywraca rytm sprzed listy, ale tylko do pierwszej ręcznej
    zmiany kroku.
14. **Zapis.** Wzorzec: trzymaj SAVE, naciśnij krok 16, puść SAVE, naciśnij krok z numerem wzorca; LCD pokazuje
    `success!`. Kit: trzymaj SAVE, naciśnij krok 8, puść i dalej
    [jak w instrukcji](instrukcja.md#zapis-kitu-i-projektu). Kit też jest ważny: generator włączył `vol` głosów 2, 3,
    4 i 6, a `vol` należy do kitu. Ustawienia generatora (`typ`, `sed` i reszta) nie zapisują się, zapisują się
    kroki. Po wyłączeniu i włączeniu LXR każde `typ` to `---`, a wzorzec gra tak samo.

## Na imprezę: granie na żywo (0.13)

W domu:

1. Zapisz każdy wzorzec, którego użyjesz. SHIFT + krok 8 cofa do zapisu, więc to Twój punkt powrotu.
2. Efekty z ekranu PLAY nie potrzebują przygotowania: biorą cały miks, bez `out` `FX` i bez slotu efektu.
3. Sprawdź najcięższy kit: `voi`, `dub`, `wrp` i `drt` na maksimum, potem SHIFT + krok 12, aż pojawi się
   `CPU ..% pk ..%`. Gdy efekt sam znika na ok. 2 sekundy, to bezpiecznik: na tym kicie zabrakło mocy.

Na scenie: PERF (drugi przycisk trybu) otwiera ekrany PLAY, każde następne naciśnięcie to następny ekran. Co robi
każda gałka: [ściąga](instrukcja.md#ściąga-granie-na-żywo).

**Cofnij (undo):** PERF, potem SHIFT i **krok 5**: efekty i scatter wyłączone od razu. **Krok 7:** płynnie, na początek
frazy. **Krok 8:** razem z krokami wzorca. Przećwicz to w domu. Nie pamiętasz kroku? Trzymaj samo SHIFT: LCD go pokaże.

- **Echo:** kręć `dub` albo zostaw na 0 i rzucaj: SHIFT + krok 4, trzymaj krok 4 na jednym uderzeniu werbla, puść,
  echo wybrzmiewa. W echo wchodzi wszystko, co gra w tej chwili, bez dołu.
- **Przestrzeń:** kręć `voi` od 64 do 100, niżej jest bardzo cicho. Echo i przestrzeń grają dalej, gdy
  zamkniesz `djf`. SHIFT + krok 1 włącza następny rodzaj: pokój, skrzek, metal, ryk i znów pokój. Z `djf` do końca
  w prawo zostaje prawie sama przestrzeń, więc przy skrzeku skręć najpierw `voi`.
- **Stopa pod palcem:** SHIFT + krok 2 i trzymaj krok 2: stopa milknie, cała reszta gra. Puść chwilę przed jedynką,
  a wraca na jedynce. Puszczona tuż po niej wraca na drugiej ćwierćnucie; LCD mówi, gdzie: `kick on the 1` albo
  `kick on the 2`. Gałki i efekty zostają tam, gdzie były.
- **Build-up:** SHIFT + krok 6 i trzymaj krok 6 dwa do czterech taktów: stopa znika, werble się zagęszczają. Puść
  przed ostatnią ćwierćnutą taktu: na jedynce wraca cały wzorzec, a efekty i scatter są wyłączone. Puszczony
  później wraca takt dalej.
- **Przejście:** podnieś kilka gałek, a potem SHIFT + krok 7: gałki wracają same i lądują na początku frazy.
  Gałka poruszona w trakcie zostaje w ręce.
- Reszta jak dotąd: rolki (trzymaj krok 1–7, tempo `rrt`), fill (krok 8), sceny (krok 9–16), freeze (SHIFT +
  krok 3), wyciszanie przyciskami głosów.
- **Nie zapisuj projektu w trakcie grania:** na końcu zapisu może krótko zabrzęczeć, jak w oryginalnym firmware.

## Generator w szczegółach

Dla ciekawych: do grania wystarczy to, co wyżej. Jak go otworzyć i jak cofnąć ścieżkę:
[instrukcja](instrukcja.md#generator-wzorców).

| Gałka | Zakres | Co ustawia |
|---|---|---|
| `typ` | `--- hat sub prc rar prp` | rodzaj; `---` tylko wyłącza generator, kroków nie rusza |
| `sty` | 0–8 | styl rodzaju (niżej); styl, którego rodzaj nie ma, idzie na najbliższy |
| `den` | 0–16 | ile na takt: ghostów (`hat`), akcentów (`prc`, `prp` styl 2), uderzeń (`sub`, tylko styl 8); w `rar` zdarzeń na 16 taktów |
| `lev` | −30…0 dB | poziom ghostów względem akcentu 127: −8 dB to velocity 51, −15 to 23, −25 to 7 |
| `var` | −4…+4 | koniec frazy ośmiotaktowej: plus dokłada, minus zabiera (`hat` w taktach 5–8, `sub` i `prc` w takcie 8) |
| `not` | −24…+24 | przesunięcie nuty w półtonach; 0 to własna wysokość głosu (nuta 60) |
| `sed` | 0–99 | ziarno: to samo daje ten sam wzorzec; kręcąc nim, przeglądasz warianty |
| `src` | 1–7 | ścieżka źródłowa: stopa, którą generator omija, a w `prp` rytm do skopiowania |
| `shf` | −8…+8 | przesunięcie kopii w krokach (`prp`, style 1 i 4) |

- Wybór `typ` wczytuje ustawienia startowe (tabela niżej), a `sed`, `src` i `shf` zostają.
- Gdy `typ` nie jest `---`, każda zmiana parametru od razu przelicza ścieżkę, także w trakcie grania, i kasuje ręczne
  poprawki. Ta sama wartość nic nie przelicza.
- Na pisanych krokach czyści p-locki, flam, shift i mikrotiming; pozostałe kroki wyłącza.
- Gdy pisze ghosty, włącza `vol` głosu, bo inaczej grałyby pełną głośnością.
- Ustawienia ma każda ścieżka osobno, tylko w pamięci: po włączeniu LXR każde `typ` to `---`. Po zmianie wzorca ekrany
  pokazują ostatnie ustawienia, a pierwszy ruch parametru, nawet na tę samą wartość, wpisuje je do nowego wzorca.
- 64 kroki wydłużają wzorzec do czterech taktów, więc zmiana wzorca czeka do końca takiej pętli.
- Stopą jest pierwszy takt ścieżki `src`; pusta albo ta sama ścieżka to kroki 1, 5, 9, 13. Przy stopie o długości
  niedzielącej 16 uderzenia w taktach 2–4 mogą na nią trafić.
- **Twoje akcenty, styl 0:** przy `typ` `---` narysuj akcenty (velocity 64 i więcej), potem wybierz `hat` albo `prc`.
  `sty` ustawia się na 0, akcenty zostają, a generator dokłada ghosty. Swoich kroków nie bierze za Twoje, ale zapomina o
  nich przy `typ` `---`, po `und`, po powrocie do zapisu wzorca i po włączeniu LXR. Bez akcentów styl 0 gra jak 1.

**Style.** Offbeaty to kroki 3, 7, 11, 15, synkopy to 2. i 4. szesnastka ćwierćnuty.

| `typ`, na LCD | Start `sty den lev var not` | Co pisze | Style |
|---|---|---|---|
| `hat`, `hat ghosts` | 1 7 −15 +1 0 | akcenty 127 i ghosty na wolnych krokach, każdy takt taki sam | 0: Twoje akcenty<br>1: akcenty na offbeatach, ghosty najchętniej na parzystych szesnastkach<br>2: gęsty, akcenty też na ćwierćnutach<br>3: ghosty najchętniej na ćwierćnutach<br>4: ghosty gdziekolwiek |
| `sub`, `ghost kick` | 1 3 −8 0 0 | ciche uderzenia między stopami, nigdy na niej (g ghost, G akcent) | 1: `...g..G....g..G.`<br>2: `...........g..G.`<br>3: `......g.......G.`<br>4: `...g.......G....`<br>5: `.......g.......G`<br>6: `...g..gg...g..GG`<br>7: jak 1, w co drugim takcie dochodzą 10 (g) i 16 (G)<br>8: z ziarna, `den` uderzeń (0 znaczy 8), najchętniej 4 7 12 15, potem 8 16, potem 10 14 |
| `prc`, `percussion` | 1 3 −13 +1 0 | takt akcentów poza stopą, w drugim takcie jeden przeniesiony, 1–3 ghosty tuż przed akcentami; takty 3–4 jak 1–2 | 0: Twoje akcenty<br>1: synkopy, potem offbeat<br>2: offbeat, potem synkopy<br>3: 3+3+2 (4 7 12 15)<br>4: wszędzie po równo |
| `rar`, `rare hits` | 1 2 0 0 0 | jeden dźwięk na granicy frazy (riser, boom), zawsze 127; `den` 0 nic nie pisze | 1: koniec frazy; `den` 1 takt 16, 2 takty 8 i 16, 3 dodaje jąkanie w takcie 16 (kroki 9–12, ratchet ×4), od 4 jąkanie w 8 i 16<br>2: początek frazy; `den` 1 co 16 taktów, 2–3 co 8, od 4 co 4<br>3: posyp, `den` kroków (do 8) poza stopą, każdy z szansą 25 %<br>4: mieszany, co 8 taktów, takt 16 i `den` − 2 kroków posypu |
| `prp`, `propagate` | 1 4 −15 0 0 | rytm ze ścieżki `src`; gdy to ta sama ścieżka, nic | 1: kopia o `shf` kroków, z velocity, warunkami i nutą źródła<br>2: `den` akcentów tam, gdzie źródło milczy<br>3: ghost przed każdym jego akcentem<br>4: jego akcenty o `shf` kroków, jako ghosty |

- `sub` kładź na osobnym głosie z krótkim, stopopodobnym dźwiękiem, np. na głosie 2 z kitu ECHO (slot 52). `var` +n
  dokłada najpierw kroki 16, 14 i 10. W `prc` dokłada najchętniej kroki 13–16, a −n w stylu 0 nic nie robi.
- Frazę robią warunki: `2:2` w takcie 4 gra w taktach 8 i 16, `4:4` w takcie 16, `1:4` w takcie 1 co 16 taktów. Licznik
  zeruje się przy START i zmianie wzorca.

## Co inaczej niż w fw 1.7

| Obszar | fw 1.7 | LICHOMAT | Od | Gdzie na LXR |
|---|---|---|---|---|
| Tempo i shuffle | większość temp gra za szybko, do 0,4 %; shuffle przesuwa tylko pierwsze uderzenie ratchetu | tempo dokładne do 0,01 %; shuffle przesuwa cały krok z ratchetami i `shf` | 0.1 | menu globalne (SHIFT + krok 12), `bpm shu` |
| Timing wyzwalania | głos startuje na początku następnego bloku audio | `smp`: start w próbce zdarzenia, zawsze 2,90 ms po nim; `blk` to timing 0.4 | 0.5 | SHIFT + krok 12 trzeci raz, gałka 4, `trg` |
| Rytm ścieżki | strona Euklid: `len` i `stp` do 16, `rot`, `mrp` | `clv` 20 gotowych rytmów, `len` 1–64, `dst` równy rozkład uderzeń, `swg` swing ścieżki, `rot` | 0.12 | kliknij wybrany głos jeszcze raz (strona rytmu, ekran 1; `rot` ekran 2) |
| Humanize, opóźnienie, tempo ścieżki | brak | `hmt hmv`, `dly` −15…+30 ms, `tmp` (11 temp) na ścieżkę | 0.2 | strona rytmu, ekran 2 (`tmp` ekran 3) |
| Mikrotiming kroku | tylko zgrubne `shf` (jednostka 1/8 kroku) | `mic` ±84 ticków (1/96 kroku); `shf` to zgrubny widok `mic` (12 ticków) | 0.6 | strona kroku, `flm shf mic`, gałka 3 |
| Szablony groove | brak | `tpl amt`: `swg lay lyb rlx 2bt psh drg`, `us1`–`us4`, osobno dla głosu w wzorcu | 0.6 (`us1`–`us4` 0.7) | strona rytmu, ekran 3 |
| Szablony głośności | brak | `vtp vdp`: `of8 ful dep qtr`, `us1`–`us4`; działają tylko z włączonym `vol` głosu | 0.7 | strona rytmu, ekran 4 |
| Własne szablony | brak | `sav` zapisuje timing i głośność kroków 1–16 do `us1`–`us4` (z trybu edycji) | 0.7 | strona rytmu, ekran 4, `sav` |
| Nagrywanie | nuta ląduje na siatce | `rqn` `off`: nuta na najbliższym kroku, zagrane przesunięcie w `mic` (błąd do 0,65 ms) | 0.6 | SHIFT + REC, `trk rqn` |
| Zerowanie mikrotimingu | brak | `clear [micro]?` zeruje `shf` i `mic` całej ścieżki | 0.7 | SHIFT + COPY, enkoder, `clear [micro]?` |
| Generator wzorców | brak | `typ sty den lev var not sed und src shf`: ghosty, ghost kicki, perkusja, rzadkie uderzenia, przeniesienie rytmu | 0.8 | strona rytmu, ekrany 5–7 |
| Warunki trigów | `prb` do 100 | `prb` 101–115: `1:2 … 4:4 Fil !Fl 1st !1s Pre !Pr` | 0.2 | strona kroku, `prb` |
| Rotacja ścieżki | brak | kroki całej ścieżki o jeden wcześniej albo później | 0.2 | SHIFT + krok 1 albo 2, nie na ekranie PLAY |
| Slide | brak | `sld` na Drum 1–3 jak w 303, czas `slt` | 0.3 | strona kroku `sld`; `slt` OSC, drugi ekran |
| Rolki | stara lista temp | nowa lista 11 temp, także 1/32 i triole (`rrt`); rolki idą po krokach ścieżki, trzymana rolka narasta przez ćwierćnutę | 0.3 (narastanie 0.12) | ekran PLAY, trzymaj krok 1–7; `rrt` na trzecim ekranie |
| Fill | brak | trzymaj krok 8: kroki `Fil` grają, `!Fl` milkną | 0.3 | ekran PLAY, krok 8 |
| Sceny mute | brak | 8 scen: COPY + krok 9–16 zapisuje, krok 9–16 przywołuje; `scn` `bar` albo `stp` | 0.3 | ekran PLAY; `scn`: SHIFT + krok 12 piąty raz |
| Ekran PLAY | `bpm rol mrp srt`, na drugim ekranie `shu` | cztery ekrany: efekty, scatter, `bpm rrt wrp mrp`, `srt vkd`; zawsze otwiera się pierwszy | 0.12 (`vkd` 0.13) | PERF, kolejne naciśnięcia |
| Podpowiedź na PLAY | brak | trzymane SHIFT zapala kroki 1–8 i pokazuje, co robią; każde naciśnięcie potwierdza LCD | 0.13 | ekran PLAY, trzymaj SHIFT |
| Efekty na cały miks | brak | `dub` echo, `voi` przestrzeń za bitem, `drt` przester z osobnym dołem, `wrp` phaser i przesuwnik częstotliwości | 0.12 | ekran PLAY 1; `wrp` ekran 3 |
| Rodzaj przestrzeni | brak | `voi` w czterech rodzajach: pokój, skrzek, metal, ryk | 0.13 | ekran PLAY, SHIFT + krok 1; `vkd` na czwartym ekranie |
| Scatter | brak | `gst rol tri gap`: cztery gałki, działają w każdym takcie, wzorzec zostaje nietknięty | 0.12 | ekran PLAY 2 |
| Rzut w echo | brak | miks wchodzi w echo `dub`, dopóki trzymasz krok 4 | 0.12 (w 0.9 w delay kitu) | ekran PLAY, SHIFT + krok 4 |
| Powrót | brak | efekty i scatter do domu od razu albo morfem na początek frazy | 0.12 | ekran PLAY, SHIFT + krok 5 albo 7 |
| Stopa pod palcem | brak | trzymany krok zabiera samą stopę, puszczenie oddaje ją na jedynce | 0.13 | ekran PLAY, SHIFT + krok 2 |
| Lądowanie | brak | trzymany krok zabiera stopę i zacieśnia groove, puszczenie wraca na jedynce | 0.12 | ekran PLAY, SHIFT + krok 6 |
| Cofnij wszystko | brak | kroki wszystkich ścieżek do ostatniego zapisu, efekty i scatter do domu, freeze off | 0.9 | ekran PLAY, SHIFT + krok 8 |
| Bezpiecznik | przeciążenie psuje dźwięk | gdy brakuje CPU, efekty z ekranu PLAY znikają na chwilę po kolei | 0.12 | zawsze |
| Pogłos | brak | `lvl siz dec ton pre mod`; w połowie częstotliwości próbkowania | 0.4 | SHIFT + krok 15 drugi raz |
| Freeze | brak | ogon trzyma się bez końca; kontrolka na żywo, nie zapisuje się w kicie | 0.4 | ekran PLAY, SHIFT + krok 3; `frz` |
| Ducking pogłosu (rumble) | brak | `dck ddp`: wybrany głos przycisza pogłos | 0.4 | SHIFT + krok 15 trzeci raz |
| Delay | czas `tim`/`rng` | `syn`: delay za tempem, też za zewnętrznym zegarem; ping-pong `Pp` także dla głosów z centrum | 0.4 (ping-pong 0.6) | SHIFT + krok 15 drugi raz, `syn` |
| Filtr DJ | brak | `djf djr` na wyjściach stereo 1 i 2, z własnym rezonansem i lekkim przesterem | 0.4 (charakter 0.12) | `djf`: ekran PLAY, gałka 1; `djr`: SHIFT + krok 15 trzeci raz |
| MIDI out | Note On i Note Off bez przesunięcia, nuty dwa razy | Note On z przesunięciem (`shf`, `mic`, `tpl`, `dly`), velocity z `vtp`, zawsze Note Off | 0.2 (`mic` `tpl` 0.6, `vtp` 0.7) | zawsze |
| Slave, zegar | tempo bez ułamków, brak SPP, gubiony reset jacka | tempo ułamkowe, Song Position Pointer, poprawki jacków `cki cko` | 0.2 | `bpm`: SHIFT + krok 12; `cki cko`: trzeci raz |
| Strona CPU | brak | `CPU pk Qmax ovf`: obciążenie i kolejka sekwencera | 0.1 | SHIFT + krok 12 czwarty raz |
| Pliki i zgodność | – | 0.8–0.13 nie zmieniają żadnego formatu; wszystkie wersje wczytują pliki 0.13. fw 1.7 gra kroki z warunkiem w każdej pętli (jak `prb` 100) | 0.8 | [zgodność z 1.7](instrukcja.md#zgodność-z-17) |

## Czego unikać

- **Zapisz wzorzec, zanim go zmienisz.** Niezapisane kroki z generatora znikają przy zmianie wzorca, jak
  każda edycja w 1.7. Ścieżka 64-krokowa wydłuża wzorzec do czterech taktów, więc zmiana wzorca czeka do końca
  takiej pętli.
- **Po ręcznych poprawkach ustaw `typ` na `---`.** Inaczej następna zmiana parametru przeliczy ścieżkę
  i skasuje poprawki.
- **Zapisz też kit.** `vol` (velocity → głośność) należy do kitu, a autoładowany kit może przywrócić `vol`
  wyłączone: wtedy ghosty grają pełną głośnością.
- **Generator pisze jedną ścieżkę naraz.** Nie ma jeszcze „całego groove'u jednym ruchem” ani wariantów
  w kolejnych wzorcach.
- **Stopa o długości niedzielącej 16 (np. 12 kroków).** Generator czyta stopę z pierwszego taktu ścieżki
  `src`, więc w taktach 2–4 uderzenia mogą trafić na stopę.
- **fw 1.7 gra kroki z warunkiem w każdej pętli.** Wzorzec z `var` i `rar` zagra na 1.7 inaczej; nie edytuj
  tam kroków z warunkiem, bo starszy edytor zamieni warunek na 100.
- **Freeze nie zapisuje się.** To kontrolka na żywo: kit zawsze zapisuje się z `frz` `off`, a wczytanie kitu
  i morph jej nie zmieniają.
- **Cofnięcie wraca do ostatniego zapisu.** Niezapisane zmiany kroków przepadają razem z bałaganem. `swg`, `tmp`,
  szablony i kit zostają, jak były.
- **Kliknięcie na gotowym rytmie zmienia, do czego wraca `---`.** Od ręcznej zmiany kroku własnym rytmem ścieżki
  jest to, co właśnie gra. Do zapisu wraca SHIFT + krok 8.
- **Scatter omija ścieżki z własnym tempem** (`tmp` inne niż `x1`), wyciszone i te z opuszczonym faderem.
- **`ech`, `sct` i `scd` z 0.9 już nie ma.** Zastąpiły je `dub` i cztery gałki scatter. Delay w slocie efektu działa
  dalej, jak w 0.8.
- **Pogłos gra w połowie częstotliwości** (tak jest od 0.4), a shuffle z szablonami `tpl` się sumuje: z szablonami
  trzymaj `shu` na 0.
