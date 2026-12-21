# Gra w Życie Conwaya (C + MPI + MPI-IO)

Kompletna implementacja projektu zaliczeniowego:
- **Program szeregowy**: `src/gol_serial.c`
- **Program równoległy 1 (`MPI_Sendrecv`)**: `src/gol_mpi_sendrecv.c` (dekompozycja wierszami + ghost rows)
- **Program równoległy 2 (*Latency Hiding*)**: `src/gol_mpi_nonblocking.c` (`MPI_Irecv` / `MPI_Isend` $\to$ obliczenia wnętrza $\to$ `MPI_Waitall` $\to$ wiersze brzegowe)
- **Bonus (+10 pkt — kolektywne MPI-IO do PGM P5)**: `src/gol_mpi_io.h` (`MPI_Type_create_subarray`, `MPI_File_write_at_all`, `MPI_File_set_view`, `MPI_File_write_all`)

## Struktura projektu

```text
.
├── Makefile
├── README.md
├── raport.md                  # Pełny raport z projektu (auto-uzupełniany wynikami)
├── src/
│   ├── gol_common.h           # Wspólna logika, deterministyczna inicjalizacja, CLI
│   ├── gol_mpi_io.h           # Kolektywny zapis PGM (P5) przez MPI-IO
│   ├── gol_serial.c           # Wersja szeregowa
│   ├── gol_mpi_sendrecv.c     # Wersja MPI z MPI_Sendrecv
│   └── gol_mpi_nonblocking.c  # Wersja MPI z ukrywaniem opóźnień (Isend/Irecv/Waitall)
└── scripts/
    ├── verify.sh              # Weryfikacja bit-w-bit (sumy kontrolne + pliki PGM)
    ├── run_benchmarks.sh      # Pomiary wydajności dla wielu N i liczby rdzeni p
    ├── slurm_benchmark.sh     # Gotowy skrypt wsadowy Slurm dla klastra HPC
    ├── analyze_results.py     # Tabele Markdown + wykresy S(p) i E(p) + aktualizacja raportu
    └── make_movie.py          # Konwersja klatek PGM -> MP4 / GIF (ffmpeg)
```

## Szybki start (Linux / WSL / Klaster HPC)

### 1. Kompilacja i weryfikacja poprawności

```bash
make all
make verify
```

### 2. Przykładowe uruchomienie ręczne

```bash
# Wersja szeregowa (bez zapisu obrazów — do pomiaru czasu)
./bin/gol_serial -n 4096 -i 500 -p random

# Wersja równoległa MPI_Sendrecv (8 procesów)
mpiexec -n 8 ./bin/gol_mpi_sendrecv -n 4096 -i 500 -p random

# Wersja równoległa Latency Hiding (8 procesów)
mpiexec -n 8 ./bin/gol_mpi_nonblocking -n 4096 -i 500 -p random

# Zapis co klatki do PGM przez kolektywne MPI-IO (wzorzec litery T)
mpiexec -n 4 ./bin/gol_mpi_nonblocking -n 256 -i 300 -p T -f 1 -o frames_T
```

Dostępne wzorce (`-p`): `random`, `T`, `glider`, `rpentomino`, `acorn`.

### 3. Badania wydajnościowe i generowanie wykresów do raportu

Na klastrze ze Slurmem:
```bash
sbatch scripts/slurm_benchmark.sh
```

Lub bezpośrednio przez `mpiexec` (parametry można nadpisać zmiennymi środowiskowymi):
```bash
SIZES="2048 4096 8192" PROCS="8 16 24 32 48 64" ITERS=500 REPEATS=3 bash scripts/run_benchmarks.sh
python3 scripts/analyze_results.py --input results/benchmarks.csv --out-dir results --update-report raport.md
```

Skrypt `analyze_results.py` generuje:
- `results/tables.md` — tabele czasów iteracji, przyspieszenia $S(p)$ i wydajności $E(p)$,
- `results/speedup_N<N>.png` — wykresy przyspieszenia (2 krzywe: `MPI_Sendrecv` i `Latency Hiding`),
- `results/efficiency_N<N>.png` — wykresy wydajności (2 krzywe: `MPI_Sendrecv` i `Latency Hiding`),
- automatycznie wpisuje tabele i wykresy do `raport.md`.

### 4. Generowanie filmów (PGM -> MP4)

```bash
make movie
```
(wymaga `ffmpeg`; wynikowe pliki trafiają do katalogu `media/`).
