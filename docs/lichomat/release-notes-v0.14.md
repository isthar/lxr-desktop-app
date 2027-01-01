# LICHOMAT v0.14: notatki do wydania

<!-- Szkic. Przed wydaniem: liczby testów i pamięci z kodu wydania, stan na urządzeniu, SHA-256 pliku. -->

> **Stan:** 0.14 nie był jeszcze na żadnym LXR-02. Sprawdziły go testy na komputerze, emulator i symulator cykli. Na urządzeniu grały dotąd 0.12 i próbna wersja 0.13. Lista sprawdzeń: U62–U67 w [hardware-checklist.md](hardware-checklist.md).

LICHOMAT to nieoficjalny firmware dla Erica Synths LXR-02. Nie jest robiony, zatwierdzany ani wspierany przez Erica Synths.

**W 0.14 ekran PLAY gra tłem.** Osiem gałek na dwóch stronach, żadnego efektu pod SHIFT, a wzorzec gra dokładnie tak, jak jest zapisany.

## Instalacja

Przed instalacją skopiuj całą kartę SD na komputer.

1. Skopiuj `LXR_V2_LICHOMAT_0.14.img` do głównego folderu karty bez zmiany nazwy i usuń stamtąd każdy inny plik `LXR*.img`.
2. Wyłącz LXR, włóż kartę, przytrzymaj przycisk enkodera i włącz LXR. Trzymaj, aż pojawi się `LXR Updater`.
3. Poczekaj na `Update OK!`. Ekran startowy pokazuje `LICHOMAT` i `v0.14 unofficial`.

Powrót: usuń `LXR_V2_LICHOMAT_0.14.img` i zainstaluj tak samo 0.12 albo oficjalny `LXR_V2_V1.7.img` od Erica Synths. Updater się nie zmienia, a kity, wzorce, projekty i piosenki zostają na karcie. Komunikaty błędów updatera wyjaśnia [building.md](../building.md#troubleshooting) (po angielsku).

## Ekran PLAY

Przycisk PERF otwiera pierwszą stronę, a potem przełącza je tam i z powrotem. Na drugiej jego dioda mruga.

| Gałka | Strona 1 | Strona 2 |
|---|---|---|
| 1 | `djf` filtr bitu, tło i echo grają dalej | `mov` ruch tła w szesnastu taktach |
| 2 | `dub` echo w tempie | `gat` bit w tle: do środka pompuje, dalej zostaje sam offbeat |
| 3 | **`voi` ile tła** | `snd` cichy akord i dalekie dźwięki |
| 4 | **`col` barwa tła** | `drt` brud |

- **BAR <** zabiera wszystkie osiem gałek do domu, od razu. Gdy nic z nich nie słychać, oddaje całe ostatnie ustawienie, tylko `djf`, `mrp` i freeze zostają w domu. **BAR >** robi to samo płynnie, w co najmniej dwa takty, i ląduje na początku czterotaktu.
- **Tło jest z Twojego bitu:** ciemna przestrzeń, a w niej cichy, nieruchomy akord w tonacji stopy. Stoi za groovem i nie udaje zdarzeń.
- **Wycisz stopę**, a tło samo się otworzy, prawie całe już w pierwszym takcie. Stopa wraca i w dwa takty je chowa.
- **Zmień kit**, a tło starego zostanie jeszcze na trzy takty pod nowym groovem.
- **Moduluj:** `VOI COL SND DUB DJF` są na końcu listy celów LFO, velocity i kroków. LFO ma nowe `8B` i `16B`: osiem i szesnaście taktów, zawsze razem z frazą.
- **Tempo** jest o jedno kliknięcie enkodera w lewo od `djf`.

Cała ściąga: [instrukcja](instrukcja.md#ściąga-granie-na-żywo).

## Poprawione

- **Wyświetlacz** nie pokazuje już `jf` albo `*.F` zamiast `DJF`. Rysowanie nowej strony wchodziło w wysyłanie starej, a zły znak zostawał, aż stronę otworzyło się jeszcze raz.
- **Kity z 1.7 brzmią jak na 1.7.** Od 0.6 ping-pong przerzucał echa inaczej niż oryginał, a od 0.5 LFO wyzwalane głosem startowało minimalnie inaczej przy każdym uderzeniu. Oba grają znowu jak w 1.7. Echo skaczące z boku na bok ma teraz własny typ `LR`.
- **`dub` nie wciąga hi-hatów:** przy `col` w środku nie robi się z nich szum między uderzeniami. Jaśniejsze echo daje `col` w prawo. Gdy ściszasz faderami cały miks, echo schodzi razem z nim, a dotąd zostawało na swoim poziomie.
- **Gałki** liczą cały obrót, także szybki. 1.7 gubił do jednej trzeciej.
- **P-lock z ręki** (trzymany krok i gałka) zapisuje się na kroku głosu, który widzisz, i niczego nie kasuje na innych.

## Zniknęło

`gst rol tri gap`, `wrp`, rodzaje `voi` i wszystko, co było pod SHIFT + krok 1–7 na PLAY. Zostało SHIFT + krok 8 (undo wzorca, gałki zostają) i SHIFT + krok 13 (zapisany kit i wzorzec).

## Zgodność

- Żaden format pliku się nie zmienia. Kity, wzorce, projekty i piosenki z 1.7 i z 0.12 wczytują się jak dotąd.
- Kit zapisany na 0.6–0.13 z ping-pongiem `Pp` zagra teraz jak na 1.7. Echo z tamtych wersji daje `LR`.
- NRPN 119–122 to `voi col snd dub`. NRPN 119 był dotąd tempem rolek.
- Gałki z PLAY nie zapisują się w kicie, LFO i p-locki z nowymi celami tak. Starszy firmware pomija je bez szkody.

## Znane ograniczenia

- Zapis projektu w trakcie grania może na końcu krótko zabrzęczeć, jak w oryginalnym firmware.
- Pozostałe ograniczenia 0.12 zostają.

## Licencja

LICHOMAT to wolne oprogramowanie na licencji GNU General Public License w wersji 3 (GPL-3.0-only), z dodatkowym zezwoleniem i warunkami z NOTICE.md; pełny kod źródłowy tego wydania jest w repozytorium pod tagiem `v0.14`. Nie ma żadnej gwarancji: instalacja jest na własne ryzyko, a Erica Synths go nie wspiera. „Erica Synths”, „LXR” i „LXR-02” to znaki towarowe Erica Synths, użyte tylko po to, by nazwać producenta, urządzenie, jego updater, jego oficjalny firmware i repozytorium tego firmware, oraz w nazwach plików aktualizacji, które muszą zaczynać się od `LXR`.

## Jak to sprawdzono

<!-- przed wydaniem uzupełnij liczby -->
