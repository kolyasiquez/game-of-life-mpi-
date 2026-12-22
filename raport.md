# Raport z projektu: Równoległa implementacja Gry w Życie Conwaya w MPI

## 1. Opis problemu i założenia implementacyjne

Gra w życie Conwaya (*Conway's Game of Life*) to automat komórkowy rozgrywany na dwuwymiarowej siatce o wymiarach $N \times N$. Każda komórka przyjmuje jeden z dwóch stanów: `0` (niezamieszkana / martwa) lub `1` (zamieszkana / żywa) i posiada 8 sąsiadów (sąsiedztwo Moore'a — w pionie, poziomie i po przekątnych). W każdej iteracji stan wszystkich komórek obliczany jest synchronicznie na podstawie poprzedniej generacji według czterech reguł:

1. Żywa komórka z 2 lub 3 żywymi sąsiadami przeżywa.
2. Żywa komórka z $\ge 4$ żywymi sąsiadami ginie z przeludnienia.
3. Żywa komórka z $< 2$ żywymi sąsiadami ginie z izolacji.
4. Martwa komórka z dokładnie 3 żywymi sąsiadami staje się żywa.

### Warunki brzegowe i reprezentacja danych

- **Warunki brzegowe**: stałe (nieperiodyczne / martwe poza granicami planszy). Dzięki temu procesy skrajne (`rank == 0` oraz `rank == p - 1`) komunikują się wyłącznie z jednym sąsiadem (odpowiednio dolnym i górnym).
- **Reprezentacja w pamięci**: jednowymiarowa tablica bajtów `uint8_t` (1 bajt na komórkę) o wymiarach `(local_rows + 2) * (N + 2)`.
  - Wiersz `0` to górny wiersz duchów (*top ghost row*), wiersz `local_rows + 1` to dolny wiersz duchów (*bottom ghost row*).
  - Kolumny `0` oraz `N + 1` to stałe zerowe kolumny brzegowe, które eliminują instrukcje warunkowe (`if`) w wewnętrznej pętli obliczającej sąsiadów, ułatwiając wektoryzację (SIMD) przez kompilator z flagą `-O3`.
  - Zastosowano podwójne buforowanie (`cur` i `next`) z bezkosztową zamianą wskaźników na końcu każdej iteracji.
- **Inicjalizacja bez procesu centralnego**: dla wzorca losowego (`random`) wykorzystano deterministyczną bezstanową funkcję skrótu SplitMix64 zależną wyłącznie od globalnych współrzędnych `(r, c)` oraz ziarna `seed`. Dzięki temu każdy proces MPI inicjalizuje niezależnie swój fragment planszy, otrzymując **identyczny** stan początkowy jak wersja szeregowa — bez jakiejkolwiek komunikacji typu `MPI_Scatter`. Dostępne wzorce: `random`, `T`, `glider`, `rpentomino`, `acorn`.

---

## 2. Opis metod zrównoleglenia (kto, kiedy i z kim się komunikuje)

### 2.1. Jednowymiarowa dekompozycja danych (podział wierszami)

Plansza $N \times N$ dzielona jest pomiędzy $p$ procesów MPI (`rank` $= 0, 1, \dots, p-1$) na spójne paski kolejnych wierszy. Gdy $N$ nie dzieli się bez reszty przez $p$, pierwsze $N \bmod p$ procesów otrzymuje o jeden wiersz więcej:

$$\text{local\_rows}(r) = \left\lfloor \frac{N}{p} \right\rfloor + \begin{cases} 1 & \text{gdy } r < N \bmod p \\ 0 & \text{w przeciwnym razie} \end{cases}$$

$$\text{row\_offset}(r) = r \cdot \left\lfloor \frac{N}{p} \right\rfloor + \min(r, N \bmod p)$$

Każdy proces utrzymuje topologię liniową sąsiadów:
- sąsiad górny: `up = (rank > 0) ? rank - 1 : MPI_PROC_NULL`,
- sąsiad dolny: `down = (rank < p - 1) ? rank + 1 : MPI_PROC_NULL`.

Żaden proces nie komunikuje się z innymi procesami poza bezpośrednimi sąsiadami `rank - 1` oraz `rank + 1` (brak procesu centralnego).

```text
  +-----------------------------------------+
  | Rank 0:  wiersze globalne [0 .. k0-1]   |
  |          [ghost_top = 0 (brak up)]      |
  |          [wiersz lokalny 1 .. k0]       |  <-- wysyłka w dół (TAG_DOWN)
  |          [ghost_bot]  <==================== odbiór z Rank 1 (TAG_UP)
  +-----------------------------------------+
                         ↕
  +-----------------------------------------+
  | Rank r:  [ghost_top]  <==================== odbiór z Rank r-1 (TAG_DOWN)
  |          [wiersz 1]   ====================> wysyłka do Rank r-1 (TAG_UP)
  |          [wiersze 2 .. kr-1 (wnętrze)]  |   (niezależne od ghost rows!)
  |          [wiersz kr]  ====================> wysyłka do Rank r+1 (TAG_DOWN)
  |          [ghost_bot]  <==================== odbiór z Rank r+1 (TAG_UP)
  +-----------------------------------------+
                         ↕
  +-----------------------------------------+
  | Rank p-1:[ghost_top]  <==================== odbiór z Rank p-2 (TAG_DOWN)
  |          [wiersz 1 .. kp-1]             |
  |          [ghost_bot = 0 (brak down)]    |
  +-----------------------------------------+
```

### 2.2. Wersja równoległa 1: `MPI_Sendrecv` (`gol_mpi_sendrecv.c`)

W każdej iteracji `iter = 1 .. iters` komunikacja jest blokująca i odbywa się przed obliczeniami w dwóch bezpiecznych przed zakleszczeniem krokach:

| Faza iteracji | Kto uczestniczy | Nadawca $\to$ Odbiorca | Przesyłane dane ($N$ bajtów) | Tag |
|---|---|---|---|---|
| 1. Wymiana w górę | Wszystkie procesy | `rank` $\to$ `rank - 1` (dla `rank > 0`) | Wiersz lokalny `1` $\to$ dolny wiersz duchów `local_rows + 1` sąsiada górnego | `TAG_UP` |
| 2. Wymiana w dół | Wszystkie procesy | `rank` $\to$ `rank + 1` (dla `rank < p - 1`) | Wiersz lokalny `local_rows` $\to$ górny wiersz duchów `0` sąsiada dolnego | `TAG_DOWN` |
| 3. Obliczenia | Wszystkie procesy | Brak komunikacji | Wszystkie własne wiersze `1 .. local_rows` | — |
| 4. Zamiana buforów | Wszystkie procesy | Brak komunikacji | Zamiana wskaźników `cur <-> next` | — |

Zastosowanie `MPI_PROC_NULL` dla `up` w procesie `0` oraz dla `down` w procesie `p - 1` sprawia, że wywołania `MPI_Sendrecv` na procesach skrajnych nie wykonują nadmiarowej komunikacji i zachowują stałe zerowe wiersze brzegowe.

### 2.3. Wersja równoległa 2: Ukrywanie opóźnień / *Latency Hiding* (`gol_mpi_nonblocking.c`)

Aby zamaskować opóźnienia sieciowe czasem obliczeń CPU, każda iteracja podzielona jest na cztery etapy:

1. **(a) Inicjalizacja operacji nieblokujących**:
   - Procesy wewnętrzne (`0 < rank < p - 1`) inicjują **4 operacje** nieblokujące:
     - `MPI_Irecv` od `rank - 1` (`TAG_DOWN`) do wiersza `0` (*top ghost row*),
     - `MPI_Isend` do `rank - 1` (`TAG_UP`) z wiersza `1`,
     - `MPI_Irecv` od `rank + 1` (`TAG_UP`) do wiersza `local_rows + 1` (*bottom ghost row*),
     - `MPI_Isend` do `rank + 1` (`TAG_DOWN`) z wiersza `local_rows`.
   - Proces skrajny `rank == 0` inicjuje wyłącznie **2 operacje** (z `rank + 1`: 1 `MPI_Irecv` + 1 `MPI_Isend`).
   - Proces skrajny `rank == p - 1` inicjuje wyłącznie **2 operacje** (z `rank - 1`: 1 `MPI_Irecv` + 1 `MPI_Isend`).
2. **(b) Obliczenie wnętrza pod-macierzy (nakładanie komunikacji z obliczeniami)**:
   - Obliczane są wiersze niewymagające danych od sąsiadów:
     - procesy wewnętrzne: wiersze `2 .. local_rows - 1`,
     - proces `0`: wiersze `1 .. local_rows - 1` (wiersz `1` ma stały zerowy górny brzeg),
     - proces `p - 1`: wiersze `2 .. local_rows` (wiersz `local_rows` ma stały zerowy dolny brzeg).
   - Bufory odbiorcze (`cur[0]` i `cur[local_rows + 1]`) nie są w tym czasie odczytywane, a zapis odbywa się wyłącznie do odrębnej tablicy `next`.
3. **(c) Oczekiwanie na zakończenie transferów**:
   - Pojedyncze wywołanie `MPI_Waitall(nreq, reqs, MPI_STATUSES_IGNORE)` gwarantuje, że wiersze duchów zostały w pełni odebrane, a bufory nadawcze są zwolnione przed zamianą wskaźników.
4. **(d) Obliczenie wierszy brzegowych**:
   - Obliczane są brakujące wiersze zależne od wierszy duchów: wiersz `1` (gdy `up != MPI_PROC_NULL`) oraz wiersz `local_rows` (gdy `down != MPI_PROC_NULL`, z obsługą przypadku brzegowego `local_rows == 1`).

### 2.4. Bonus: Kolektywny zapis obrazu planszy do pliku PGM z użyciem MPI-IO (`gol_mpi_io.h`)

Zamiast gromadzić całą macierz w procesie `0` (co tworzyłoby wąskie gardło pamięciowe i komunikacyjne), zaimplementowano w pełni równoległy, kolektywny zapis binarnego pliku **PGM (P5)** przy użyciu **MPI-IO**:

1. `MPI_Type_create_subarray` tworzy raz na początku programu typ pochodny opisujący 2D wycinek macierzy `[N, N]` danego procesu: rozmiar `[local_rows, N]` od pozycji `[row_offset, 0]` w porządku wierszowym (`MPI_ORDER_C`).
2. Przy zapisie klatki wszystkie procesy kolektywnie otwierają plik (`MPI_File_open`) i ustawiają jego docelowy rozmiar (`MPI_File_set_size`).
3. Nagłówek ASCII formatu P5 (`"P5\n<N> <N>\n255\n"`) zapisywany jest kolektywnie przez `MPI_File_write_at_all` (proces `0` przekazuje długość nagłówka, pozostałe procesy `0` bajtów).
4. `MPI_File_set_view` ustawia widok pliku przesunięty o `header_len` bajtów z użyciem typu podmacierzy `filetype`.
5. `MPI_File_write_all` wykonuje **kolektywny zapis równoległy** rozłącznych pasków pikseli (`0` = martwa, `255` = żywa), po czym plik jest zamykany (`MPI_File_close`).

Zapis PGM jest domyślnie wyłączony (`-f 0`), aby nie zniekształcać pomiarów wydajnościowych.

---

## 3. Listingi kodu źródłowego

### 3.1. Wspólny nagłówek: `src/gol_common.h`

```c
#ifndef GOL_COMMON_H
#define GOL_COMMON_H

#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <direct.h>
static inline double gol_wall_time(void) {
    LARGE_INTEGER freq, counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (double)counter.QuadPart / (double)freq.QuadPart;
}
static inline int gol_mkdir(const char *path) {
    if (_mkdir(path) == 0 || errno == EEXIST) return 0;
    return -1;
}
#else
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
static inline double gol_wall_time(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}
static inline int gol_mkdir(const char *path) {
    if (mkdir(path, 0755) == 0 || errno == EEXIST) return 0;
    return -1;
}
#endif

typedef enum {
    INIT_RANDOM = 0,
    INIT_T,
    INIT_GLIDER,
    INIT_RPENTOMINO,
    INIT_ACORN
} InitPattern;

typedef struct {
    int n;
    int iters;
    InitPattern pattern;
    const char *pattern_name;
    uint64_t seed;
    double density;
    int save_every;
    const char *out_dir;
    int verify;
    int csv;
} GolConfig;

static inline uint64_t gol_splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

static inline uint8_t gol_initial_cell(int r, int c, int n, InitPattern pat, uint64_t seed, double density) {
    switch (pat) {
        case INIT_RANDOM: {
            uint64_t key = (((uint64_t)(uint32_t)r) << 32) | (uint64_t)(uint32_t)c;
            uint64_t h = gol_splitmix64(key ^ gol_splitmix64(seed));
            double u = (double)(h >> 11) * (1.0 / 9007199254740992.0);
            return (u < density) ? 1 : 0;
        }
        case INIT_T: {
            int half = n / 2;
            int top_row = n / 4;
            int bot_row = (3 * n) / 4;
            int left_col = n / 4;
            int right_col = (3 * n) / 4;
            if (r == top_row && c >= left_col && c <= right_col) return 1;
            if (c == half && r >= top_row && r <= bot_row) return 1;
            return 0;
        }
        case INIT_GLIDER: {
            int r0 = n / 4, c0 = n / 4;
            if ((r == r0 && c == c0 + 1) ||
                (r == r0 + 1 && c == c0 + 2) ||
                (r == r0 + 2 && c >= c0 && c <= c0 + 2)) return 1;
            return 0;
        }
        case INIT_RPENTOMINO: {
            int r0 = n / 2, c0 = n / 2;
            if ((r == r0 - 1 && (c == c0 || c == c0 + 1)) ||
                (r == r0 && (c == c0 - 1 || c == c0)) ||
                (r == r0 + 1 && c == c0)) return 1;
            return 0;
        }
        case INIT_ACORN: {
            int r0 = n / 2, c0 = n / 2;
            if ((r == r0 - 1 && c == c0 - 2) ||
                (r == r0 && c == c0) ||
                (r == r0 + 1 && (c == c0 - 3 || c == c0 - 2 || c == c0 + 1 || c == c0 + 2 || c == c0 + 3))) return 1;
            return 0;
        }
    }
    return 0;
}

static inline void gol_init_rows(uint8_t *grid, int local_rows, int row_offset, int n,
                                 int stride, const GolConfig *cfg) {
    memset(grid, 0, (size_t)(local_rows + 2) * (size_t)stride);
    for (int lr = 1; lr <= local_rows; ++lr) {
        int gr = row_offset + (lr - 1);
        uint8_t *row_ptr = grid + (size_t)lr * (size_t)stride;
        for (int c = 1; c <= n; ++c) {
            row_ptr[c] = gol_initial_cell(gr, c - 1, n, cfg->pattern, cfg->seed, cfg->density);
        }
    }
}

static inline void gol_compute_row(const uint8_t * restrict cur,
                                   uint8_t * restrict next,
                                   int lr, int n, int stride) {
    const uint8_t *up   = cur  + (size_t)(lr - 1) * (size_t)stride;
    const uint8_t *mid  = cur  + (size_t)lr       * (size_t)stride;
    const uint8_t *down = cur  + (size_t)(lr + 1) * (size_t)stride;
    uint8_t *dst        = next + (size_t)lr       * (size_t)stride;

    for (int c = 1; c <= n; ++c) {
        int neighbors =
            up[c - 1]   + up[c]   + up[c + 1] +
            mid[c - 1]            + mid[c + 1] +
            down[c - 1] + down[c] + down[c + 1];
        uint8_t alive = mid[c];
        dst[c] = (uint8_t)((neighbors == 3) | (alive & (neighbors == 2)));
    }
}

static inline void gol_compute_rows(const uint8_t * restrict cur,
                                    uint8_t * restrict next,
                                    int r_start, int r_end, int n, int stride) {
    for (int lr = r_start; lr <= r_end; ++lr) {
        gol_compute_row(cur, next, lr, n, stride);
    }
}

static inline void gol_decompose_rows(int n, int rank, int size,
                                      int *out_local_rows, int *out_row_offset) {
    int base = n / size;
    int rem  = n % size;
    *out_local_rows = base + (rank < rem ? 1 : 0);
    *out_row_offset = rank * base + (rank < rem ? rank : rem);
}
#endif
```

*(Pełny plik wraz z parserem argumentów CLI i funkcją sumy kontrolnej znajduje się w `src/gol_common.h`.)*

### 3.2. Kolektywny zapis PGM przez MPI-IO: `src/gol_mpi_io.h`

```c
#ifndef GOL_MPI_IO_H
#define GOL_MPI_IO_H

#include <mpi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    int n;
    int local_rows;
    int row_offset;
    int rank;
    int header_len;
    char header[64];
    MPI_Datatype filetype;
    uint8_t *pixel_buf;
} GolMpiPgmWriter;

static inline int gol_mpi_pgm_init(GolMpiPgmWriter *w, int n, int local_rows,
                                   int row_offset, int rank) {
    w->n = n;
    w->local_rows = local_rows;
    w->row_offset = row_offset;
    w->rank = rank;
    w->header_len = snprintf(w->header, sizeof(w->header), "P5\n%d %d\n255\n", n, n);
    if (w->header_len <= 0 || w->header_len >= (int)sizeof(w->header)) return -1;

    w->pixel_buf = (uint8_t *)malloc((size_t)local_rows * (size_t)n);
    if (!w->pixel_buf) return -1;

    int sizes[2]    = { n, n };
    int subsizes[2] = { local_rows, n };
    int starts[2]   = { row_offset, 0 };

    if (MPI_Type_create_subarray(2, sizes, subsizes, starts,
                                 MPI_ORDER_C, MPI_UNSIGNED_CHAR, &w->filetype) != MPI_SUCCESS) {
        free(w->pixel_buf);
        w->pixel_buf = NULL;
        return -1;
    }
    MPI_Type_commit(&w->filetype);
    return 0;
}

static inline int gol_mpi_pgm_write(GolMpiPgmWriter *w, MPI_Comm comm,
                                    const char *path, const uint8_t *grid, int stride) {
    for (int lr = 1; lr <= w->local_rows; ++lr) {
        const uint8_t *src = grid + (size_t)lr * (size_t)stride + 1;
        uint8_t *dst = w->pixel_buf + (size_t)(lr - 1) * (size_t)w->n;
        for (int c = 0; c < w->n; ++c) {
            dst[c] = src[c] ? 255U : 0U;
        }
    }

    MPI_File fh;
    if (MPI_File_open(comm, path, MPI_MODE_CREATE | MPI_MODE_WRONLY,
                      MPI_INFO_NULL, &fh) != MPI_SUCCESS) {
        return -1;
    }

    MPI_Offset total_bytes = (MPI_Offset)w->header_len + (MPI_Offset)w->n * (MPI_Offset)w->n;
    MPI_File_set_size(fh, total_bytes);

    MPI_File_write_at_all(fh, 0,
                          w->header, (w->rank == 0) ? w->header_len : 0,
                          MPI_CHAR, MPI_STATUS_IGNORE);

    MPI_File_set_view(fh, (MPI_Offset)w->header_len,
                      MPI_UNSIGNED_CHAR, w->filetype,
                      "native", MPI_INFO_NULL);

    MPI_File_write_all(fh, w->pixel_buf, w->local_rows * w->n,
                       MPI_UNSIGNED_CHAR, MPI_STATUS_IGNORE);

    MPI_File_close(&fh);
    return 0;
}

static inline void gol_mpi_pgm_free(GolMpiPgmWriter *w) {
    if (w->pixel_buf) {
        MPI_Type_free(&w->filetype);
        free(w->pixel_buf);
        w->pixel_buf = NULL;
    }
}
#endif
```

### 3.3. Program szeregowy: `src/gol_serial.c`

```c
#include "gol_common.h"
#include <inttypes.h>

static int write_pgm_serial(const char *path, const uint8_t *grid, int n, int stride, uint8_t *row_buf) {
    FILE *fp = fopen(path, "wb");
    if (!fp) { perror("fopen"); return -1; }
    fprintf(fp, "P5\n%d %d\n255\n", n, n);
    for (int r = 1; r <= n; ++r) {
        const uint8_t *src = grid + (size_t)r * (size_t)stride + 1;
        for (int c = 0; c < n; ++c) row_buf[c] = src[c] ? 255U : 0U;
        if (fwrite(row_buf, 1, (size_t)n, fp) != (size_t)n) { fclose(fp); return -1; }
    }
    fclose(fp);
    return 0;
}

int main(int argc, char **argv) {
    GolConfig cfg;
    int parse_rc = gol_parse_args(argc, argv, &cfg, 1);
    if (parse_rc != 0) return (parse_rc > 0) ? 0 : 1;

    int n = cfg.n;
    int stride = n + 2;
    size_t grid_bytes = (size_t)(n + 2) * (size_t)stride;
    uint8_t *cur  = (uint8_t *)calloc(grid_bytes, 1);
    uint8_t *next = (uint8_t *)calloc(grid_bytes, 1);
    uint8_t *row_buf = (cfg.save_every > 0) ? (uint8_t *)malloc((size_t)n) : NULL;

    if (cfg.save_every > 0) gol_mkdir(cfg.out_dir);
    gol_init_rows(cur, n, 0, n, stride, &cfg);

    char frame_path[512];
    if (cfg.save_every > 0) {
        snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, 0);
        write_pgm_serial(frame_path, cur, n, stride, row_buf);
    }

    double t_start = gol_wall_time();
    for (int iter = 1; iter <= cfg.iters; ++iter) {
        gol_compute_rows(cur, next, 1, n, n, stride);
        uint8_t *tmp = cur; cur = next; next = tmp;

        if (cfg.save_every > 0 && (iter % cfg.save_every == 0)) {
            snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, iter);
            write_pgm_serial(frame_path, cur, n, stride, row_buf);
        }
    }
    double t_end = gol_wall_time();

    double total_time = t_end - t_start;
    double avg_iter_time = (cfg.iters > 0) ? (total_time / (double)cfg.iters) : 0.0;
    printf("[serial] N=%d iters=%d total=%.6f s avg_iter=%.6f ms\n",
           n, cfg.iters, total_time, avg_iter_time * 1e3);

    free(row_buf); free(cur); free(next);
    return 0;
}
```

*(Pełny plik z obsługą opcji `--verify` i `--csv` oraz kontrolą błędów alokacji: `src/gol_serial.c`.)*

### 3.4. Program równoległy 1 (`MPI_Sendrecv`): `src/gol_mpi_sendrecv.c`

```c
/* Główna pętla symulacji w src/gol_mpi_sendrecv.c */
MPI_Barrier(MPI_COMM_WORLD);
double t_start = MPI_Wtime();

for (int iter = 1; iter <= cfg.iters; ++iter) {
    /* 1. Wysłanie górnego wiersza do sąsiada wyżej i odbiór dolnego wiersza duchów */
    MPI_Sendrecv(cur + (size_t)1 * (size_t)stride + 1,
                 n, MPI_UNSIGNED_CHAR, up, TAG_UP,
                 cur + (size_t)(local_rows + 1) * (size_t)stride + 1,
                 n, MPI_UNSIGNED_CHAR, down, TAG_UP,
                 MPI_COMM_WORLD, MPI_STATUS_IGNORE);

    /* 2. Wysłanie dolnego wiersza do sąsiada niżej i odbiór górnego wiersza duchów */
    MPI_Sendrecv(cur + (size_t)local_rows * (size_t)stride + 1,
                 n, MPI_UNSIGNED_CHAR, down, TAG_DOWN,
                 cur + (size_t)0 * (size_t)stride + 1,
                 n, MPI_UNSIGNED_CHAR, up, TAG_DOWN,
                 MPI_COMM_WORLD, MPI_STATUS_IGNORE);

    /* 3. Obliczenie nowej generacji wszystkich lokalnych wierszy */
    gol_compute_rows(cur, next, 1, local_rows, n, stride);

    uint8_t *tmp = cur;
    cur = next;
    next = tmp;

    /* 4. Opcjonalny kolektywny zapis PGM przez MPI-IO */
    if (cfg.save_every > 0 && (iter % cfg.save_every == 0)) {
        snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, iter);
        gol_mpi_pgm_write(&pgm, MPI_COMM_WORLD, frame_path, cur, stride);
    }
}

MPI_Barrier(MPI_COMM_WORLD);
double t_end = MPI_Wtime();
```

### 3.5. Program równoległy 2 (*Latency Hiding*): `src/gol_mpi_nonblocking.c`

```c
/* Wyznaczenie zakresu wierszy niezależnych od wierszy duchów */
int inner_start = (up   == MPI_PROC_NULL) ? 1          : 2;
int inner_end   = (down == MPI_PROC_NULL) ? local_rows : (local_rows - 1);

MPI_Barrier(MPI_COMM_WORLD);
double t_start = MPI_Wtime();

for (int iter = 1; iter <= cfg.iters; ++iter) {
    MPI_Request reqs[4];
    int nreq = 0;

    /* (a) Inicjalizacja nieblokujących operacji MPI (4 dla wnętrza, 2 dla skrajnych) */
    if (up != MPI_PROC_NULL) {
        MPI_Irecv(cur + (size_t)0 * (size_t)stride + 1,
                  n, MPI_UNSIGNED_CHAR, up, TAG_DOWN, MPI_COMM_WORLD, &reqs[nreq++]);
        MPI_Isend(cur + (size_t)1 * (size_t)stride + 1,
                  n, MPI_UNSIGNED_CHAR, up, TAG_UP, MPI_COMM_WORLD, &reqs[nreq++]);
    }
    if (down != MPI_PROC_NULL) {
        MPI_Irecv(cur + (size_t)(local_rows + 1) * (size_t)stride + 1,
                  n, MPI_UNSIGNED_CHAR, down, TAG_UP, MPI_COMM_WORLD, &reqs[nreq++]);
        MPI_Isend(cur + (size_t)local_rows * (size_t)stride + 1,
                  n, MPI_UNSIGNED_CHAR, down, TAG_DOWN, MPI_COMM_WORLD, &reqs[nreq++]);
    }

    /* (b) Obliczenie wierszy wewnętrznych (niezależnych od sąsiadów) */
    if (inner_start <= inner_end) {
        gol_compute_rows(cur, next, inner_start, inner_end, n, stride);
    }

    /* (c) Oczekiwanie na zakończenie wszystkich rozpoczętych operacji MPI */
    if (nreq > 0) {
        MPI_Waitall(nreq, reqs, MPI_STATUSES_IGNORE);
    }

    /* (d) Obliczenie wierszy skrajnych wymagających wierszy duchów */
    if (local_rows == 1) {
        if (up != MPI_PROC_NULL || down != MPI_PROC_NULL) {
            gol_compute_row(cur, next, 1, n, stride);
        }
    } else {
        if (up != MPI_PROC_NULL) {
            gol_compute_row(cur, next, 1, n, stride);
        }
        if (down != MPI_PROC_NULL) {
            gol_compute_row(cur, next, local_rows, n, stride);
        }
    }

    uint8_t *tmp = cur;
    cur = next;
    next = tmp;

    /* Opcjonalny kolektywny zapis PGM przez MPI-IO */
    if (cfg.save_every > 0 && (iter % cfg.save_every == 0)) {
        snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, iter);
        gol_mpi_pgm_write(&pgm, MPI_COMM_WORLD, frame_path, cur, stride);
    }
}

MPI_Barrier(MPI_COMM_WORLD);
double t_end = MPI_Wtime();
```

---

## 4. Metodyka badań i weryfikacja poprawności

### 4.1. Weryfikacja poprawności

Poprawność implementacji równoległych zweryfikowano automatycznym skryptem `scripts/verify.sh` (uruchamianym przez `make verify`), który:
1. Porównuje liczbę żywych komórek oraz 64-bitowy skrót XOR-SplitMix64 końcowej planszy pomiędzy wersją szeregową, `MPI_Sendrecv` i `Latency Hiding` dla 5 wzorców (`random`, `T`, `glider`, `rpentomino`, `acorn`), rozmiarów niepodzielnych przez liczbę procesów (np. $N \in \{89, 97, 101, 113, 128\}$) oraz $p \in \{1, 2, 3, 4, 7\}$.
2. Porównuje **bajt po bajcie** (`cmp -s`) pliki PGM (P5) zapisane szeregowo oraz kolektywnie przez MPI-IO dla $N = 103, p = 5$.

### 4.2. Metodyka pomiarów wydajności

- Zapis plików graficznych PGM oraz redukcja weryfikacyjna są **wyłączone** podczas pomiarów (`-f 0`, bez `--verify`).
- Mierzony jest czas wykonania pętli obliczeniowej pomiędzy barierami `MPI_Barrier` (`MPI_Wtime`, maksymalny czas spośród procesów z `MPI_Reduce(..., MPI_MAX)`).
- Średni czas jednej iteracji obliczany jest jako:
  $$T_{\text{iter}}(N, p) = \frac{T_{\text{total}}(N, p)}{\text{liczba iteracji}}$$
- Przyspieszenie i wydajność zrównoleglenia wyznaczane są względem wersji szeregowej dla tego samego rozmiaru planszy $N$:
  $$S(N, p) = \frac{T_{\text{iter, serial}}(N)}{T_{\text{iter}}(N, p)}, \qquad E(N, p) = \frac{S(N, p)}{p}$$
- Pomiary przeprowadzane są dla serii liczb rdzeni $p \in \{8, 16, 24, 32, 48, 64\}$ oraz kilku rozmiarów planszy $N \in \{2048, 4096, 8192\}$ (po 500 iteracji, mediana z 3 powtórzeń).

---

## 5. Wyniki badań eksperymentalnych (tabele i wykresy)

> **Środowisko pomiarowe:** Klaster obliczeniowy w sali A226 (`mordor3.wi.pb.edu.pl`), węzły z procesorami Intel Core i9-14900KF (8 rdzeni P na węzeł), 192 GB RAM, sieć Gigabit Ethernet, Ubuntu 22.04 LTS, OpenMPI (`gcc -O3`). Każdy punkt pomiarowy to **mediana z 3 powtórzeń** po 500 iteracji (wzorzec `random`, bez zapisu PGM). Surowe dane: `results/benchmarks.csv`.

<!-- BENCHMARK_RESULTS_START -->
### Plansza $N = 2048 \times 2048$ (500 iteracji, wzorzec `random`)

Czas bazowy wersji szeregowej ($p = 1$): **$T_1 = 1.2815$ ms/iterację** (czas całkowity: `0.6408 s`).

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 0.1692 | 0.1701 | 7.572 | 7.535 | 0.946 (94.6%) | 0.942 (94.2%) |
| 16 | 0.3242 | 0.2410 | 3.953 | 5.317 | 0.247 (24.7%) | 0.332 (33.2%) |
| 24 | 0.2963 | 0.2411 | 4.325 | 5.314 | 0.180 (18.0%) | 0.221 (22.1%) |
| 32 | 0.2836 | 0.2389 | 4.519 | 5.363 | 0.141 (14.1%) | 0.168 (16.8%) |
| 48 | 0.3957 | 0.2247 | 3.239 | 5.704 | 0.067 (6.7%) | 0.119 (11.9%) |
| 64 | 0.2886 | 0.2335 | 4.440 | 5.488 | 0.069 (6.9%) | 0.086 (8.6%) |

![Przyspieszenie N=2048](results/speedup_N2048.svg)
![Wydajność N=2048](results/efficiency_N2048.svg)

### Plansza $N = 4096 \times 4096$ (500 iteracji, wzorzec `random`)

Czas bazowy wersji szeregowej ($p = 1$): **$T_1 = 5.3348$ ms/iterację** (czas całkowity: `2.6674 s`).

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 0.7033 | 0.7076 | 7.585 | 7.539 | 0.948 (94.8%) | 0.942 (94.2%) |
| 16 | 0.7459 | 0.5322 | 7.153 | 10.025 | 0.447 (44.7%) | 0.627 (62.7%) |
| 24 | 0.6024 | 0.4774 | 8.856 | 11.175 | 0.369 (36.9%) | 0.466 (46.6%) |
| 32 | 0.5465 | 0.4822 | 9.762 | 11.064 | 0.305 (30.5%) | 0.346 (34.6%) |
| 48 | 0.5265 | 0.4654 | 10.132 | 11.464 | 0.211 (21.1%) | 0.239 (23.9%) |
| 64 | 0.4915 | 0.3630 | 10.854 | 14.698 | 0.170 (17.0%) | 0.230 (23.0%) |

![Przyspieszenie N=4096](results/speedup_N4096.svg)
![Wydajność N=4096](results/efficiency_N4096.svg)

### Plansza $N = 8192 \times 8192$ (500 iteracji, wzorzec `random`)

Czas bazowy wersji szeregowej ($p = 1$): **$T_1 = 21.3393$ ms/iterację** (czas całkowity: `10.6697 s`).

| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | $S_{\text{sendrecv}}(p)$ | $S_{\text{nonblocking}}(p)$ | $E_{\text{sendrecv}}(p)$ | $E_{\text{nonblocking}}(p)$ |
|---:|---:|---:|---:|---:|---:|---:|
| 8 | 2.8599 | 2.8338 | 7.461 | 7.530 | 0.933 (93.3%) | 0.941 (94.1%) |
| 16 | 1.7959 | 1.7404 | 11.882 | 12.261 | 0.743 (74.3%) | 0.766 (76.6%) |
| 24 | 1.3253 | 1.2598 | 16.102 | 16.939 | 0.671 (67.1%) | 0.706 (70.6%) |
| 32 | 1.1119 | 1.0364 | 19.192 | 20.591 | 0.600 (60.0%) | 0.643 (64.3%) |
| 48 | 0.8724 | 0.8338 | 24.462 | 25.592 | 0.510 (51.0%) | 0.533 (53.3%) |
| 64 | 0.7640 | 0.7143 | 27.930 | 29.873 | 0.436 (43.6%) | 0.467 (46.7%) |

![Przyspieszenie N=8192](results/speedup_N8192.svg)
![Wydajność N=8192](results/efficiency_N8192.svg)

<!-- BENCHMARK_RESULTS_END -->

### 5.1. Wnioski z przeprowadzonych badań

- **Skalowanie w obrębie 1 węzła ($p = 8$)**: Wszystkie rozmiary planszy osiągają niemal idealną wydajność **93.3% – 94.8%** ($S(8) \approx 7.5\times$), ponieważ komunikacja między procesami odbywa się w pamięci współdzielonej jednego węzła.
- **Przejście na komunikację międzywęzłową ($p \ge 16$, Gigabit Ethernet)**:
  - Dla małej planszy **$N = 2048$** czas obliczeń w iteracji jest bardzo krótki (~0.17 ms), więc narzut opóźnień sieciowych Gigabit Ethernet dominuje powyżej 1 węzła — przyspieszenie zatrzymuje się w okolicy $4.5\times$ (`MPI_Sendrecv`) i $5.5\times$ (`Latency Hiding`).
  - Dla większych plansz (**$N = 4096$** i **$N = 8192$**) stosunek obliczeń $O(N^2/p)$ do komunikacji $O(N)$ jest znacznie korzystniejszy, dzięki czemu program skaluje się stabilnie aż do **64 rdzeni**, osiągając **$S(64) = 29.87\times$** ($E = 46.7\%$) dla $N = 8192$.
- **Przewaga *Latency Hiding* nad `MPI_Sendrecv`**: Przy komunikacji sieciowej ($p \ge 16$) wersja nieblokująca (`MPI_Isend`/`MPI_Irecv` + obliczenia wnętrza + `MPI_Waitall`) wygrywa w **każdym punkcie pomiarowym**:
  - dla $N = 2048, p = 48$: `0.2247 ms` vs `0.3957 ms` (**+76% wyższe przyspieszenie**),
  - dla $N = 4096, p = 64$: `0.3630 ms` vs `0.4915 ms` ($14.70\times$ vs $10.85\times$, **+35% szybciej**),
  - dla $N = 8192, p = 64$: `0.7143 ms` vs `0.7640 ms` ($29.87\times$ vs $27.93\times$, **+7% szybciej**).

---

## 6. Wizualizacja i generowanie filmów (PGM $\to$ MP4)

Polecenie `make movie` generuje przykładowe klatki PGM przy użyciu kolektywnego MPI-IO i koduje je do kompaktowych plików MP4 (H.264, skalowanie *nearest-neighbor* zachowujące ostrość komórek, rozmiar ok. 0,5–2 MB — bezpieczny dla limitów platformy CEZ):

- `media/gol_T.mp4` — ewolucja wzorca litery `T` ($200 \times 200$, 300 iteracji),
- `media/gol_rpentomino.mp4` — ewolucja wzorca `R-pentomino` ($200 \times 200$, 400 iteracji).
