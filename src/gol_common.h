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
    int save_every;       /* 0 = disabled, k > 0 = save every k-th iteration (plus iter 0) */
    const char *out_dir;  /* Output directory for PGM files */
    int verify;           /* 1 = compute & print final alive count and hash after timing */
    int csv;              /* 1 = print single machine-readable CSV summary line */
} GolConfig;

/* Stateless deterministic hash (SplitMix64) so every MPI rank initializes
   its exact slice of a random board identically to the serial version
   without any central scatter communication. */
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
            double u = (double)(h >> 11) * (1.0 / 9007199254740992.0); /* [0, 1) */
            return (u < density) ? 1 : 0;
        }
        case INIT_T: {
            /* Centered letter T spanning half the board */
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
            int r0 = n / 4;
            int c0 = n / 4;
            if ((r == r0 && c == c0 + 1) ||
                (r == r0 + 1 && c == c0 + 2) ||
                (r == r0 + 2 && c >= c0 && c <= c0 + 2)) {
                return 1;
            }
            return 0;
        }
        case INIT_RPENTOMINO: {
            int r0 = n / 2;
            int c0 = n / 2;
            if ((r == r0 - 1 && (c == c0 || c == c0 + 1)) ||
                (r == r0 && (c == c0 - 1 || c == c0)) ||
                (r == r0 + 1 && c == c0)) {
                return 1;
            }
            return 0;
        }
        case INIT_ACORN: {
            int r0 = n / 2;
            int c0 = n / 2;
            if ((r == r0 - 1 && c == c0 - 2) ||
                (r == r0 && c == c0) ||
                (r == r0 + 1 && (c == c0 - 3 || c == c0 - 2 || c == c0 + 1 || c == c0 + 2 || c == c0 + 3))) {
                return 1;
            }
            return 0;
        }
    }
    return 0;
}

static inline void gol_init_rows(uint8_t *grid, int local_rows, int row_offset, int n,
                                 int stride, const GolConfig *cfg) {
    /* Zero entire buffer including ghost rows (0 and local_rows+1) and ghost columns (0 and n+1) */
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
        /* Alive survives with 2 or 3 neighbors; dead becomes alive with 3 neighbors */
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

static inline void gol_local_checksum(const uint8_t *grid, int local_rows, int row_offset,
                                      int n, int stride,
                                      uint64_t *out_alive, uint64_t *out_hash) {
    uint64_t alive = 0;
    uint64_t hash = 0;
    for (int lr = 1; lr <= local_rows; ++lr) {
        uint64_t gr = (uint64_t)(row_offset + (lr - 1));
        const uint8_t *row_ptr = grid + (size_t)lr * (size_t)stride;
        for (int c = 1; c <= n; ++c) {
            if (row_ptr[c]) {
                alive++;
                uint64_t key = (gr << 32) | (uint64_t)(c - 1);
                hash ^= gol_splitmix64(key);
            }
        }
    }
    *out_alive = alive;
    *out_hash = hash;
}

static inline int gol_parse_pattern(const char *s, InitPattern *out) {
    if (strcmp(s, "random") == 0) { *out = INIT_RANDOM; return 0; }
    if (strcmp(s, "T") == 0 || strcmp(s, "t") == 0) { *out = INIT_T; return 0; }
    if (strcmp(s, "glider") == 0) { *out = INIT_GLIDER; return 0; }
    if (strcmp(s, "rpentomino") == 0) { *out = INIT_RPENTOMINO; return 0; }
    if (strcmp(s, "acorn") == 0) { *out = INIT_ACORN; return 0; }
    return -1;
}

static inline void gol_print_usage(const char *prog) {
    fprintf(stderr,
            "Usage: %s [options]\n"
            "  -n, --size N           Board dimension N (NxN), default 1024\n"
            "  -i, --iters K          Number of iterations, default 500\n"
            "  -p, --pattern NAME     Initial pattern: random | T | glider | rpentomino | acorn (default: random)\n"
            "  -s, --seed SEED        PRNG seed for random pattern (default: 42)\n"
            "  -d, --density P        Initial alive probability for random pattern (default: 0.30)\n"
            "  -o, --out-dir DIR      Directory for PGM frames (default: frames)\n"
            "  -f, --save-every K     Save PGM frame every K iterations (0 = disabled, default: 0)\n"
            "      --verify           Compute and print final alive count and board hash after timing\n"
            "      --csv              Print machine-readable CSV summary line\n"
            "  -h, --help             Show this help message\n",
            prog);
}

static inline int gol_parse_args(int argc, char **argv, GolConfig *cfg, int is_root) {
    cfg->n = 1024;
    cfg->iters = 500;
    cfg->pattern = INIT_RANDOM;
    cfg->pattern_name = "random";
    cfg->seed = 42ULL;
    cfg->density = 0.30;
    cfg->save_every = 0;
    cfg->out_dir = "frames";
    cfg->verify = 0;
    cfg->csv = 0;

    for (int i = 1; i < argc; ++i) {
        if ((strcmp(argv[i], "-n") == 0 || strcmp(argv[i], "--size") == 0) && i + 1 < argc) {
            cfg->n = atoi(argv[++i]);
        } else if ((strcmp(argv[i], "-i") == 0 || strcmp(argv[i], "--iters") == 0) && i + 1 < argc) {
            cfg->iters = atoi(argv[++i]);
        } else if ((strcmp(argv[i], "-p") == 0 || strcmp(argv[i], "--pattern") == 0) && i + 1 < argc) {
            cfg->pattern_name = argv[++i];
            if (gol_parse_pattern(cfg->pattern_name, &cfg->pattern) != 0) {
                if (is_root) fprintf(stderr, "Unknown pattern: %s\n", cfg->pattern_name);
                return -1;
            }
        } else if ((strcmp(argv[i], "-s") == 0 || strcmp(argv[i], "--seed") == 0) && i + 1 < argc) {
            cfg->seed = strtoull(argv[++i], NULL, 10);
        } else if ((strcmp(argv[i], "-d") == 0 || strcmp(argv[i], "--density") == 0) && i + 1 < argc) {
            cfg->density = atof(argv[++i]);
        } else if ((strcmp(argv[i], "-o") == 0 || strcmp(argv[i], "--out-dir") == 0) && i + 1 < argc) {
            cfg->out_dir = argv[++i];
        } else if ((strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--save-every") == 0) && i + 1 < argc) {
            cfg->save_every = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--verify") == 0) {
            cfg->verify = 1;
        } else if (strcmp(argv[i], "--csv") == 0) {
            cfg->csv = 1;
        } else if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            if (is_root) gol_print_usage(argv[0]);
            return 1;
        } else {
            if (is_root) {
                fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
                gol_print_usage(argv[0]);
            }
            return -1;
        }
    }

    if (cfg->n < 3 || cfg->iters < 0 || cfg->save_every < 0) {
        if (is_root) fprintf(stderr, "Invalid parameters: N >= 3, iters >= 0, save_every >= 0 required\n");
        return -1;
    }
    return 0;
}

static inline void gol_decompose_rows(int n, int rank, int size,
                                      int *out_local_rows, int *out_row_offset) {
    int base = n / size;
    int rem  = n % size;
    *out_local_rows = base + (rank < rem ? 1 : 0);
    *out_row_offset = rank * base + (rank < rem ? rank : rem);
}

#endif /* GOL_COMMON_H */
