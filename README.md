# MC_clone

Gra wokselowa (voxel) z trybem wieloosobowym, napisana od zera w **C++20** i **OpenGL 4.6**.
Projekt składa się z autorytatywnego serwera, który generuje świat i liczy fizykę, oraz klienta, który renderuje świat i przewiduje ruch gracza.

## Funkcje

**Świat**
- Proceduralne generowanie terenu (FastNoise2): 13 biomów, wysokie góry z nawisami, rzeki, jaskinie, rudy
- Poziom morza `y = 128`, wysokość świata 512 bloków (kolumny chunków 16×512×16)
- Drzewa i rośliny zależne od biomu, rozmieszczane deterministycznie z seeda
- Wioski z mieszkańcami, ruiny z piwnicami, płynąca woda
- Dzień i noc, chmury, deszcz i śnieg, wspólne dla wszystkich graczy
- Trzy „ciche miejsca” (nieskończone biura, baseny, ulica o zmierzchu) z własnymi zasadami, światłem i zapisem
- Generowanie i kompresja terenu w puli wątków dopasowanej do procesora, najpierw najbliżej graczy
- Oszczędne przechowywanie bloków: paleta i 0, 4 lub 8 bitów na blok

**Sieć** (ENet, UDP, port `1234`)
- Serwer autorytatywny, 60 ticków na sekundę, do 32 graczy
- Predykcja ruchu po stronie klienta i rekoncyliacja ze stanem z serwera
- Strumieniowanie chunków w promieniu widzenia (domyślnie 32 chunki) oraz ich wyładowywanie
- Prosta kompresja chunków (warstwy i chunki jednolite wysyłane jako jeden bajt), patrz `core/include/ChunkCompression.hpp`
- Stawianie i niszczenie bloków synchronizowane między graczami
- Logowanie z nazwą gracza i sprawdzaną wersją protokołu; serwer weryfikuje każdy pakiet
- Inni gracze widoczni w świecie: animowana postać, płynny ruch, nazwa nad głową
- Zwierzęta, ryby, potwory i mieszkańcy wiosek symulowani na serwerze
- Czat z komendami (`/help`)
- Zapis świata i graczy na dysku (tylko zmienione chunki, co 10 sekund i przy zamykaniu)

**Rozgrywka**
- Menu główne, gra jednoosobowa (serwer uruchamia się sam) i wieloosobowa, ustawienia, pauza
- Tryb przetrwania i kreatywny; ekwipunek z 36 miejscami, crafting, narzędzia, zdrowie
- Mapa okolicy w rogu ekranu, wiadra na wodę
- Uprawa pszenicy: nasiona z wysokiej trawy, szybszy wzrost przy wodzie, chleb
- Sadzonki z liści, z których wyrastają nowe drzewa pięciu gatunków
- Otwierane drzwi
- Łóżka: przespanie nocy (gdy śpią wszyscy gracze) i własne miejsce odrodzenia
- Kopanie trwa zależnie od bloku i narzędzia, bloki wypadają jako przedmioty; o wszystkim decyduje serwer

**Renderowanie**
- 8 bajtów na ścianę bloku (pozycja, kierunek, tekstura, ambient occlusion, miejsce na światło); narożniki wylicza shader
- Jeden bufor na wszystkie ściany, powiększany w razie potrzeby
- Rysowane jest tylko to, co widzi kamera: kolumny, chunki i ściany zwrócone w jej stronę
- Stałe 60 ticków na sekundę w grze i płynny obraz przy dowolnej liczbie klatek
- `glMultiDrawElementsIndirect` z persistent-mapped buffer na komendy rysowania
- Tablica tekstur (`GL_TEXTURE_2D_ARRAY`) 16×16
- Osobny przebieg dla przezroczystej wody
- Światło nieba i lamp liczone razem z siatką chunka; ciemne jaskinie, pochodnie
- Daleki teren do 1536 bloków w coraz mniejszej dokładności (LOD), odwrócony bufor głębi
- Widok z pierwszej osoby i dwa widoki z trzeciej osoby (z kolizją kamery)

## Struktura projektu

```
core/      Kod wspólny dla klienta i serwera: bloki, pakiety, kompresja chunków, fizyka
server/    Serwer: pętla ticków, generowanie świata, obsługa graczy
client/    Klient: okno, renderowanie, sieć, sterowanie
  Shaders/   Shadery GLSL (świat, gracz)
  textures/  Tekstury bloków
bot/       Gracze bez grafiki do testów obciążenia serwera
tests/     Testy jednostkowe
tools/     Skrypty: testy, porównywanie obrazów, pomiary wydajności
docs/      Przewodnik po kodzie i dziennik zmian
deps/      Submoduł FastNoise2
```

Jak to wszystko działa razem, pokazuje interaktywny przewodnik [`docs/guide/index.html`](docs/guide/index.html)
(po angielsku, otwiera się w przeglądarce bez internetu). Historia zmian z opisami jest w [`docs/journal/`](docs/journal/).

## Wymagania

- Kompilator z obsługą C++20 (GCC 11+, Clang 14+ lub MSVC 2022)
- CMake 3.14+ (zalecane 3.26+)
- Karta graficzna i sterownik z obsługą **OpenGL 4.6**
- Git (zależności są pobierane przy konfiguracji)
- Linux: nagłówki X11 i OpenGL, np. na Ubuntu/Debianie:
  ```bash
  sudo apt install build-essential cmake libx11-dev libxrandr-dev libxinerama-dev \
                   libxcursor-dev libxi-dev libgl1-mesa-dev libwayland-dev libxkbcommon-dev
  ```

GLFW, ENet, GLM i Dear ImGui pobiera automatycznie `FetchContent`. GLAD i stb_image są w repozytorium.

## Budowanie

```bash
git clone --recurse-submodules <adres-repozytorium> MC_clone
cd MC_clone

# jeśli sklonowano bez --recurse-submodules:
git submodule update --init --recursive

cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Powstają dwa pliki wykonywalne: `build/server_app` i `build/client_app`. Shadery i tekstury są kopiowane obok klienta automatycznie przy każdym buildzie.

## Uruchamianie

Najprościej (Linux): jedno polecenie buduje i uruchamia grę, a na laptopie lub komputerze z dwiema
kartami wybiera kartę NVIDIA. Potem wystarczy wybrać „Singleplayer”:

```bash
./play.sh
```

Ręcznie, w osobnych terminalach:

```bash
cd build
./server_app
./client_app --host 127.0.0.1
```

Klienta trzeba uruchamiać z katalogu, w którym leży, bo shadery i tekstury są ładowane ze ścieżek względnych. Bez
`--host` i `--port` klient pokazuje menu główne.

| Opcja | Program | Znaczenie |
|---|---|---|
| `--port 1234` | oba | Port serwera |
| `--host 127.0.0.1` | klient | Adres serwera |
| `--name Ola` | klient | Nazwa gracza (1–16 liter, cyfr lub `_`) |
| `--vsync 0` | klient | Wyłącza synchronizację pionową |
| `--fps-limit 120` | klient | Ogranicza liczbę klatek na sekundę |
| `--data .` | klient | Folder ze światami i ustawieniami |
| `--mode survival` | serwer | Tryb nowych graczy: `survival` lub `creative` |
| `--creatures 1` | serwer | Zwierzęta i potwory |
| `--time -1` | serwer | Zatrzymuje porę dnia (w tickach, doba to 72000) |
| `--seed 67` | serwer | Ziarno nowego świata |
| `--world world` | serwer | Folder z zapisem świata; pusty (`""`) wyłącza zapis |

`play.sh` trzyma światy w folderze `worlds/` i przekazuje swoje opcje klientowi, np. `./play.sh --name Ola`.

Serwer zatrzymuje polecenie `exit` w jego konsoli albo `Ctrl+C`.

## Sterowanie

| Klawisz | Akcja |
|---|---|
| `W` `A` `S` `D` | Ruch |
| `Spacja` | Skok / w górę (wolna kamera) |
| `Lewy Shift` | W dół (wolna kamera) |
| Lewy przycisk myszy | Kopanie, atak |
| Prawy przycisk myszy | Stawianie bloku, jedzenie, nabieranie i wylewanie wody |
| `1`–`9`, kółko myszy | Wybór przedmiotu |
| `E` | Ekwipunek i crafting |
| `Q` | Wyrzucenie przedmiotu |
| `F3` | Informacje: FPS, pozycja, pora dnia |
| `F5` | Przełączanie widoku: 1. osoba → 3. osoba z tyłu → 3. osoba z przodu |
| `F2` | Wolna kamera (włącz/wyłącz) |
| `P` | Włączanie/wyłączanie fizyki |
| `T` | Czat, `/` otwiera go od razu z komendą (`/help`) |
| `M` | Mapa: mała, duża, wyłączona |
| `F1` | Ukrywa interfejs |
| `Esc` | Pauza |

## Wersja dla Windows 11 (kompilowana na Ubuntu)

Wymaga pakietu `g++-mingw-w64-x86-64-posix`.

```bash
cmake -S . -B build-windows -G Ninja -DCMAKE_TOOLCHAIN_FILE=tools/windows-toolchain.cmake
cmake --build build-windows --target client_app server_app
```

Do uruchomienia potrzebne są `client_app.exe`, `server_app.exe` oraz foldery `Shaders` i `textures` w jednym miejscu.

## Testy

```bash
tools/check.sh
```

Buduje projekt, uruchamia testy jednostkowe i 35 krótkich gier w ukrytym oknie, na obu kartach graficznych (ok. 3 minuty).
`tools/play_test.py look --line 2000` udaje wolne łącze 2 Mbit/s. Zrzuty ekranu trafiają
do `test-output/`. `tools/benchmark.py --dry-run test` mierzy wydajność.

## Opcje deweloperskie

W `CMakeLists.txt` są zakomentowane definicje, które można włączyć:

- `DEBUG` dla `client_app`: callback debugowy OpenGL i nakładka Dear ImGui
- `PERFORMANCE_DEBUG` dla `server_app`: czasy poszczególnych etapów każdego ticku

Parametry świata są w `core/include/WorldConfig.hpp`, seed i poziom wody w `server/include/World.hpp`, a zasięg widzenia i TPS w `server/include/Server.hpp`.

## Biblioteki

- [GLFW](https://github.com/glfw/glfw): okno i wejście
- [GLAD](https://github.com/Dav1dde/glad): ładowanie funkcji OpenGL
- [GLM](https://github.com/g-truc/glm): matematyka
- [ENet](https://github.com/lsalzman/enet): sieć UDP
- [FastNoise2](https://github.com/Auburn/FastNoise2): szum do generowania terenu
- [Dear ImGui](https://github.com/ocornut/imgui): menu i interfejs
- [stb_image](https://github.com/nothings/stb): wczytywanie tekstur
- [unordered_dense](https://github.com/martinus/unordered_dense): szybkie hash mapy
