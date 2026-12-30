# LICHOMAT: jeden wieczór bez DAW (H12 na 0.3, potem 0.8 na LXR-02)

Ten plan idzie przed `test-session-v0.6.md`. Nie potrzebuje DAW, interfejsu MIDI, SendMIDI ani MIDI
Monitora: tylko LXR-02, karta SD z czytnikiem, słuchawki albo monitory na wyjściu 1, telefon i kartka.
Komputer służy tylko do kopiowania plików na kartę. Procedury są w `docs/lichomat/hardware-checklist.md`
(kroki, **Expected**, **Record**); tu jest kolejność, czas i to, co zapisać. Instalacja:
`build/images/README.txt`, punkt 3.

- **Część 1, v0.3:** H12. Jego `pk` wybiera częstotliwość pogłosu dla 0.4–0.8 (plan D41, Q34).
- **Część 2, v0.8:** firmware na pliku 0.8 z pogłosem wybranym przez H12, na Twoim kicie: CPU z pogłosem,
  generator wzorców (U42–U45) i funkcje 0.2–0.3 (warunki, rotacja, fill, sceny wyciszeń). 0.8 zawiera 0.1–0.7,
  więc wystarcza jedna instalacja; pliku 0.7 nie potrzeba.

**Czas:** pozycje z ★ z instalacjami ok. 2 h 10 min (bez przygotowania). Reszta jest opcjonalna. Po każdym
bloku części 2 można przerwać.

## Pliki

| Plik w `build/images/` | Do czego | SHA-256 |
|---|---|---|
| `ci-0.3/LXR_V2_LICHOMAT_0.3.img` | H12 | `d630eabc…` |
| `po-H12/polowa/LXR_V2_LICHOMAT_0.8.img` | część 2, gdy P ≤ 63 | `6c2f35eb…` |
| `po-H12/lean/LXR_V2_LICHOMAT_0.8.img` | część 2, gdy P ≥ 64 albo U20 dojdzie do 95 | `77351033…` |
| `fw-1.7/LXR_V2_V1.7.img` | opcjonalnie H13 | `cdb1ca37…` |
| `h12/PROJ62` (folder) | projekt `H12 CPU` | — |

Plik z `polowa/` to `main` (0.8 ze scalonym `v0.6-half`), plik z `lean/` to gałąź `v0.8-lean` (0.8 ze scalonym
`v0.6-lean`); oba mają poprawkę offsetu DC pogłosu (E7.7). Bierz pliki 0.8 tylko z `build/images/`: starszy
plik 0.8 z `build/wt-v08` (`c510de04…`) nie ma E7.7.

## Przygotowanie (dzień wcześniej, ok. 30 min)

- [ ] `cd /Users/tk/Code/lxr/build/images && shasum -a 256 -c SHA256SUMS`: każda linia `OK`.
- [ ] Wzorce i kity zapisane od ostatniego zapisu Twojego projektu leżą w roboczym folderze karty, a
      wczytanie innego projektu (tu `H12 CPU` w H12 kroku 3) go czyści, tak jak w 1.7. Jeśli takie są,
      zapisz projekt teraz (SAVE, `Project`, na obecnym firmware); inaczej zostaną tylko w kopii karty.
- [ ] **Kopia całej karty SD** na komputer, do folderu z datą. Bez niej nie zaczynaj.
- [ ] Skopiuj `h12/PROJ62` na kartę (jeśli `PROJ62` już tam jest, pod innym wolnym numerem `PROJnn`).
- [ ] **Twój kit do części 2:** w **tej kopii na karcie** usuń `52-.SND` i skopiuj tam jeden ze swoich kitów
      (plik `NN-NAZWA.SND` z folderu Twojego projektu) jako `52-NAZWA.SND`. Dwa pliki o tym samym numerze to
      loteria: LXR bierze pierwszy, jaki znajdzie. Najlepiej kit, w którym Drum 2 to krótki, miękki, niski
      dźwięk (ghost kicki w U43), a głos 5 coś długiego, np. szum (rzadkie uderzenia w U44). Każdy inny kit też
      sprawdzi firmware: generator pisze te same kroki, tylko inaczej to brzmi.
- [ ] W głównym folderze karty sam plik `LXR_V2_LICHOMAT_0.3.img` z folderu `ci-0.3/` (bez folderu), żaden
      inny `LXR*.img`.
- [ ] Oba pliki 0.8 zostaw na Macu w folderach `polowa/` i `lean/` (ta sama nazwa: nie zmieniaj jej).
- [ ] Kartka z wzorem z „Co zapisać”, telefon do filmowania ekranu CPU.

**Okablowanie:** wyjście 1 do słuchawek albo monitorów; USB i MIDI niepotrzebne.

**Zapisujesz tylko w `H12 CPU`.** W swoich projektach nic nie zapisuj i niczego w nich nie edytuj (autozapis
`tmp.pat` i `tmp.snd` przeniósłby zmiany do następnego startu). `H12 CPU` ma własne ustawienia globalne
(karta init): BPM, `shu`, `trg`, `kcm` ustawiaj według sprawdzenia i ich nie zapisuj osobno.

## Część 1: v0.3 i H12 (ok. 20 min) ★

- [ ] ★ Instalacja 0.3 („Installing an update file”). Zapisz ekran startowy (`LICHOMAT` / `v0.3 unofficial`).
- [ ] ★ **H2 krok 1** („H2: files from 1.7”): start z Twoją kartą bez `glo.cfg error`, ustawienia jak w 1.7.
- [ ] ★ **H12** („H12: CPU meter”). Kroki 1–2 na projekcie, który wczytał się przy starcie. Krok 3: LOAD,
      `Project`, `H12 CPU` (BPM 140), START, strona CPU; **nagraj ekran telefonem przez 30 s**, P to najwyższe
      `pk`. Krok 4: `TYP` `off` na stronie FX. Krok 5: `kcm` `Aut`, zmiana wzorca 0 → 1 → 0 w trakcie grania.
      Zapisz: krok 1 (czy ekran został, co zmieniły gałki); `CPU pk Qmax ovf`, BPM, kit i efekt z kroków 2–5;
      P.

### Decyzja po H12

Ekran ucina ułamek (63 to 63,00–63,99); granica planu to 63,28.

| P | pogłos w 0.4–0.8 | plik do części 2 |
|---|---|---|
| 63 lub mniej | połowa (domyślna, Q34) | `po-H12/polowa/LXR_V2_LICHOMAT_0.8.img` |
| 64 lub więcej | lean: połowa bez wczesnych odbić, mokry sygnał mono | `po-H12/lean/LXR_V2_LICHOMAT_0.8.img` |

Przy 63 bierz połowę: U20 sprawdzi zapas. Pełnej częstotliwości nie ma (Q34). Na 0.3 nic więcej nie rób.

## Część 2: v0.8

**Inaczej niż w liście:** H1, U20 i U30 robisz na pliku 0.8, a nie na 0.1, 0.4 i 0.5 (0.8 je zawiera); po
H13 wracasz na 0.8, nie na 0.1. U42–U45 idą bez U38–U41 (nie zależą od nich). U20 robisz z `trg` `blk`
(timing 0.4). Ekran startowy nie odróżnia `polowa/` od `lean/`: przy wynikach podawaj pierwsze 8 znaków
SHA-256 pliku.

### 2.1 Instalacja 0.8 i H1 (10 min) ★

- [ ] ★ Karta do komputera: usuń plik 0.3, jeśli jeszcze tam jest, skopiuj plik 0.8 z decyzji, zainstaluj.
- [ ] ★ **H1** („H1: start-up screen”), krok 2. Zapisz obie linie (`LICHOMAT` / `v0.8 unofficial`) po
      `Update OK!` i po wyłączeniu i włączeniu. LXR wczyta ostatni projekt, `H12 CPU`.

### 2.2 CPU z pogłosem (10 min) ★

`H12 CPU`, wzorzec 0, BPM 140, delay w slocie (strona FX: `typ` `del`; jeśli po H12 kroku 4 jest `off`,
ustaw `del`). Każdy odczyt: 30 s na stronie CPU (film), `CPU pk Qmax ovf`.

- [ ] ★ **U20** („U20: CPU with the reverb”), kroki 1–4, z `trg` `blk` (menu globalne, druga podstrona).
      Krok 1 to zarazem U30 krok 1.
- [ ] ★ **U30 krok 2** („U30: CPU with E6.10”): ustawienia U20 kroku 1 (`lvl` 100, `djf` 64, freeze
      wyłączony), `trg` `smp`.
- [ ] ★ **Odczyt dodatkowy** (spoza listy): to samo z `djf` 30, czyli U20 krok 2 z `trg` `smp`. To domyślne
      `trg` 0.8 z najdroższym układem; lista mierzy `djf` 30 tylko z `blk`. Potem `djf` 64.
- [ ] Opcjonalnie od razu **U30 krok 3** (5 min): retrigger LFO na głosach 1–6, z `smp`. Nic nie zapisuj.

| U20 kroki 1–3, U30, odczyt dodatkowy | co dalej |
|---|---|
| `pk` < 95, `ovf` 0, bez trzasków | zostajesz na tym pliku |
| U20: `pk` ≥ 95 albo trzaski na `polowa/` | zainstaluj plik z `lean/`, U20 jeszcze raz |
| U20: to samo na `lean/` | napisz mi od razu; resztę rób na lean |
| `pk` ≥ 95 tylko z `smp` | napisz mi (poprawka z U30, nie lean); 2.3 rób jak zwykle, z `smp` |

Krok 4: lista oczekuje najwyżej 2 punktów od P (na 0.4); na 0.8 zapisz, ile wyszło.

### 2.3 Generator: U42–U45 (50 min) ★

Setup i ekrany: „U42–U45: the pattern generator (0.8)”; po polsku `docs/lichomat/praca-z-lichomat.md`.

- [ ] ★ Setup: w `H12 CPU` **najpierw** wzorzec 1, **potem** LOAD, kit, 52 (Twój kit z przygotowania; z `kcm` `Aut`
      wybór wzorca wczytuje jego kit, tu kit 0). Wzorzec 1 ma już stopę (głos 1) na krokach 1, 5, 9, 13 i nic
      więcej, wszystkie ścieżki po 16 kroków: **tych kroków nie naciskaj** (zgasłyby), sprawdź tylko LED-y.
      BPM 128, `shu` 0, `trg` `smp`. `vol` (przycisk wyboru 3, ekran `dst amt vol`) sprawdź na głosach 2, 3, 4
      i 6 i wyłącz tam, gdzie jest włączony: wyłączony pokaże, że generator go włącza (U42, U43, U45).
- [ ] ★ **U42** („U42: hats from the generator”), kroki 1–5. Zapisz: PASS/FAIL kroków, `sty den lev`, które
      pasują, czy −15 dB to za głośno, czy za cicho.
- [ ] ★ **U43** („U43: ghost kicks, percussion, propagation”), kroki 1–5. Zapisz: PASS/FAIL, style do
      zostawienia.
- [ ] ★ **U44** („U44: rare hits over 16 bars”), kroki 1–3, z wyciszonymi głosami 2–4 i 6 (żeby było słychać
      rzadkie uderzenia głosu 5). Potem włącz je z powrotem, przed U45. Zapisz: PASS/FAIL, takty,
      w których zagrał głos 5.
- [ ] ★ **U45** („U45: saving, other firmware, CPU”), kroki 1, 2, 3, 5.
      - Krok 1: kit zapisz w slot 51 (nie w 52–55), **potem LOAD, kit, 51, i dopiero wtedy zapisz wzorzec**
        w jego slot (1). Sam zapis kitu nie zmienia kitu przypisanego do wzorca: bez tego wczytania zmiana
        wzorca z `kcm` `Aut` wczytałaby z powrotem kit 52 sprzed zmian.
      - Krok 2: trzeci, pusty wzorzec to np. 2.
      - Po kroku 3, przed krokiem 5: **zapisz projekt** `H12 CPU` (SAVE, `Project`, jego slot, potwierdź,
        przy `Edit Name? [y/N]` jeszcze raz, jak w U3 kroku 2), z BPM 140. Zapisy wzorca i kitu idą do
        roboczego folderu karty, a wczytanie innego projektu (H2) go czyści; bez zapisu projektu wzorzec
        i kit z U45 by zniknęły, a 2.7 nie miałoby czego grać.
      - Krok 4: część z 0.7 odpada, część z 1.7 jest w 2.7.
      - Zapisz: PASS/FAIL, z kroku 5 `CPU pk Qmax ovf` i BPM.

### 2.4 Funkcje 0.2 i 0.3 (40 min) ★

W `H12 CPU`, na wzorcach 3 i dalej (wzorce 1 i 2 zostają z U45), z Twoim kitem 52; każde sprawdzenie zaczyna od
pustego wzorca, wszystkie ścieżki po 16 kroków. Kroki i **Expected** są w liście; zapisz PASS/FAIL każdego kroku.

- [ ] ★ **U12** („U12: trig conditions”, 10 min): warunki kroków (`prb` powyżej 100 na stronie kroku).
- [ ] ★ **U13** („U13: rotation”, 5 min): SHIFT + krok 1 i SHIFT + krok 2 przesuwają ścieżkę razem z ratchetem
      i parametr-lockiem.
- [ ] ★ **U15** („U15: fill”, 10 min): tryb fill, krok 8 trzymany w trybie wykonawczym.
- [ ] ★ **U16** („U16: mute scenes”, 15 min): sceny wyciszeń na krokach 9–16 trybu wykonawczego. Projekt P z listy
      to `H12 CPU`: tu wolno zapisać wzorzec i projekt.

### 2.5 Opcjonalnie, w `H12 CPU`

Na pustym wzorcu (np. 10 i dalej), nie w swoich projektach; nic nie zapisuj.

- [ ] **U21** kroki 1–4 i 6 (krok 5 wymaga NRPN) i **U22** (15 min): pogłos, freeze i rumble na ostatecznej
      częstotliwości, na ucho.
- [ ] **U31** („U31: sound”, 10 min): `trg` `smp` i `blk` brzmią tak samo (stopa z transjentem, linia acid
      ze slide’ami na Drum 1).
- [ ] **U23** kroki 1, 2, 4, 5 i **U24** kroki 1–3 i 5 (20 min): delay zsynchronizowany z tempem i filtr DJ,
      na ucho (U23: echa wobec kroków zamiast pomiaru; U24: wyjście 2, czyli hihaty, posłuchaj osobno, po
      przełożeniu kabla). U23 krok 3 i U24 krok 4 potrzebują zegara MIDI albo NRPN.
- [ ] **U34 krok 3** i **U38 kroki 3–4** (10 min): szablony timingu i głośności na hihatach, na ucho.

### 2.6 Twoje projekty (10 min)

- [ ] **H2** kroki 2–4 na 0.8: Twój projekt, zmiany wzorców w trakcie grania, inny projekt, piosenka (SHIFT +
      START). Nic nie zapisuj. Zapisz: nazwy projektów, co się nie wczytało albo brzmi inaczej. Ostatni
      wczytany projekt zostaje startowym, więc skończ na swoim.

### 2.7 Opcjonalnie na koniec: H13 i U45 krok 4 (20 min)

Tylko po zapisie projektu `H12 CPU` z 2.3.

- [ ] Zainstaluj 1.7 (**H13** krok 1). LOAD, `Project`, `H12 CPU`, wzorzec 1, zagraj (nic nie zapisuj;
      **Expected** z U45 kroku 4 dla 1.7). H13 krok 2 na Twoim projekcie. Potem znowu plik 0.8: LOAD,
      `Project`, `H12 CPU`, wzorzec 1, zagraj (U45 krok 4: jak w kroku 1). Na koniec wczytaj swój projekt.
      Albo zostań na 1.7.

## Na później

- **Z DAW, MIDI Monitorem, SendMIDI albo klawiaturą MIDI** (plan `test-session-v0.6.md`, dostosuję go do 0.8):
  H3–H11, U2, U3 krok 8, U4 (CC 1 z klawiatury), U8 (nagrania z 0.1), U10, U11, U17 (odstępy z nagrania),
  U18, U27–U29, U33, U34 kroki 1–2, U35, U38 kroki 1–2, U39, U40, X4; U21 krok 5, U23 krok 3, U24 krok 4,
  U32 krok 3 (timing jak w U27); opcjonalne X1–X3 (źródło zegara i bramek na gniazdach).
- **Bez DAW, poza tym wieczorem:** U1, U3 kroki 1–7 i 9, U5–U7, U9, U14, U19, U25, U26, U32
  kroki 1–2, U36, U38 krok 5 (plik 0.6), U37 i U41 (ręcznie `mic` na ok. 110 krokach), U45 krok 4 z 0.7
  (plik 0.7) i to, co zostanie z 2.5 i 2.7. Do tego powtórka tego, co nie przejdzie.

## Co zapisać i jak przekazać

**P napisz mi od razu po H12**, nawet jeśli dalej coś się nie uda. Resztę wyślij wiadomością albo zdjęciem
kartki (strona arkusza z planu 0.6 nie ma U42–U45 ani kitów). Przy każdym sprawdzeniu: PASS, FAIL, SKIPPED
albo „częściowo” z pominiętymi krokami, data, wartości z **Record**, plik (8 znaków SHA-256). Dołącz filmy
ekranu CPU. Przy FAIL: co słychać albo widać i w którym kroku. Nic tu nie jest jeszcze zaliczone.

```
Sesja 0.8, <data>
H12 (0.3, d630eabc): krok 1 ...; 2 CPU .. pk .. Qmax .. ovf .. (kit ..); 3 ...; 4 ...; 5 ...; P = ..
Plik 0.8: polowa / lean, SHA-256 ........     H1: ... / ...
U20 (blk): 1 ...; 2 ...; 3 ...; 4 ...     U30 krok 2 (smp): ...     dodatkowy (smp, djf 30): ...
U42: 1-5 ...; sty den lev ...; -15 dB ...     U43: 1-5 ...; style ...
U44: 1-3 ...; takty głosu 5 ...     U45: 1 .. 2 .. 3 .. 5 CPU .. pk .. Qmax .. ovf .. (BPM 140)
Kit 52 (nazwa): ...     U12: ...; U13: ...; U15: ...; U16: ...
H2: krok 1 (0.3) ...; kroki 2-4 (0.8) ...
Opcjonalnie: U30 krok 3 ...; U21 ...; U22 ...; U31 ...; U23 ...; U24 ...; U34/U38 ...; H13 i U45 krok 4 ...
```

## Jeśli coś pójdzie nie tak

- Aktualizacja się nie udała albo ekran stoi: wyłącz i zainstaluj jeszcze raz; updater się nie zmienia.
- LICHOMAT zachowuje się źle (zawiesza się, szumi, nie zapisuje): wróć do 1.7 (`fw-1.7/LXR_V2_V1.7.img`, H13)
  i napisz mi, przy którym sprawdzeniu.
- Pliki na karcie zepsute: w komputerze usuń zawartość karty i skopiuj z powrotem całą kopię.
- Sprawdzenie nie przechodzi: zapisz, co widzisz, i idź dalej.
