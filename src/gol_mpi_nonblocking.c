#include "gol_common.h"
#include "gol_mpi_io.h"

#include <inttypes.h>
#include <mpi.h>

#define TAG_UP   100
#define TAG_DOWN 101

int main(int argc, char **argv) {
    MPI_Init(&argc, &argv);

    int rank = 0, size = 1;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    GolConfig cfg;
    int parse_rc = gol_parse_args(argc, argv, &cfg, rank == 0);
    if (parse_rc != 0) {
        MPI_Finalize();
        return (parse_rc > 0) ? 0 : 1;
    }

    if (size > cfg.n) {
        if (rank == 0) {
            fprintf(stderr, "Error: Board size N (%d) must be >= MPI process count (%d)\n",
                    cfg.n, size);
        }
        MPI_Finalize();
        return 1;
    }

    int n = cfg.n;
    int local_rows = 0, row_offset = 0;
    gol_decompose_rows(n, rank, size, &local_rows, &row_offset);

    int stride = n + 2;
    size_t grid_bytes = (size_t)(local_rows + 2) * (size_t)stride;

    uint8_t *cur  = (uint8_t *)calloc(grid_bytes, 1);
    uint8_t *next = (uint8_t *)calloc(grid_bytes, 1);
    if (!cur || !next) {
        fprintf(stderr, "Rank %d: failed to allocate %zu bytes per grid\n", rank, grid_bytes);
        free(cur);
        free(next);
        MPI_Abort(MPI_COMM_WORLD, 1);
    }

    GolMpiPgmWriter pgm;
    pgm.pixel_buf = NULL;
    if (cfg.save_every > 0) {
        int dir_err = 0;
        if (rank == 0) {
            if (gol_mkdir(cfg.out_dir) != 0) {
                fprintf(stderr, "Error: cannot create output directory '%s'\n", cfg.out_dir);
                dir_err = 1;
            }
        }
        MPI_Bcast(&dir_err, 1, MPI_INT, 0, MPI_COMM_WORLD);
        if (dir_err) {
            free(cur);
            free(next);
            MPI_Finalize();
            return 1;
        }
        if (gol_mpi_pgm_init(&pgm, n, local_rows, row_offset, rank) != 0) {
            fprintf(stderr, "Rank %d: failed to initialize MPI-IO PGM writer\n", rank);
            free(cur);
            free(next);
            MPI_Abort(MPI_COMM_WORLD, 1);
        }
    }

    gol_init_rows(cur, local_rows, row_offset, n, stride, &cfg);

    int up   = (rank > 0)        ? (rank - 1) : MPI_PROC_NULL;
    int down = (rank < size - 1) ? (rank + 1) : MPI_PROC_NULL;

    /* Determine rows that do NOT depend on neighbor ghost rows */
    int inner_start = (up   == MPI_PROC_NULL) ? 1          : 2;
    int inner_end   = (down == MPI_PROC_NULL) ? local_rows : (local_rows - 1);

    char frame_path[512];
    if (cfg.save_every > 0) {
        snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, 0);
        if (gol_mpi_pgm_write(&pgm, MPI_COMM_WORLD, frame_path, cur, stride) != 0) {
            if (rank == 0) fprintf(stderr, "Error: MPI-IO write failed for %s\n", frame_path);
            gol_mpi_pgm_free(&pgm);
            free(cur);
            free(next);
            MPI_Abort(MPI_COMM_WORLD, 1);
        }
    }

    MPI_Barrier(MPI_COMM_WORLD);
    double t_start = MPI_Wtime();

    for (int iter = 1; iter <= cfg.iters; ++iter) {
        MPI_Request reqs[4];
        int nreq = 0;

        /* (a) Initiate non-blocking communication (4 ops for interior ranks, 2 for boundary ranks) */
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

        /* (b) Latency hiding: compute interior rows independent of neighbor ghost rows */
        if (inner_start <= inner_end) {
            gol_compute_rows(cur, next, inner_start, inner_end, n, stride);
        }

        /* (c) Wait for all initiated non-blocking communication operations to finish */
        if (nreq > 0) {
            MPI_Waitall(nreq, reqs, MPI_STATUSES_IGNORE);
        }

        /* (d) Compute boundary rows that depend on received ghost rows */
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

        /* Optional collective MPI-IO output to PGM */
        if (cfg.save_every > 0 && (iter % cfg.save_every == 0)) {
            snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, iter);
            if (gol_mpi_pgm_write(&pgm, MPI_COMM_WORLD, frame_path, cur, stride) != 0) {
                if (rank == 0) fprintf(stderr, "Error: MPI-IO write failed for %s\n", frame_path);
                gol_mpi_pgm_free(&pgm);
                free(cur);
                free(next);
                MPI_Abort(MPI_COMM_WORLD, 1);
            }
        }
    }

    MPI_Barrier(MPI_COMM_WORLD);
    double t_end = MPI_Wtime();

    double local_elapsed = t_end - t_start;
    double total_time = 0.0;
    MPI_Reduce(&local_elapsed, &total_time, 1, MPI_DOUBLE, MPI_MAX, 0, MPI_COMM_WORLD);
    double avg_iter_time = (cfg.iters > 0) ? (total_time / (double)cfg.iters) : 0.0;

    unsigned long long global_alive = 0, global_hash = 0;
    if (cfg.verify) {
        uint64_t l_alive = 0, l_hash = 0;
        gol_local_checksum(cur, local_rows, row_offset, n, stride, &l_alive, &l_hash);
        unsigned long long la = (unsigned long long)l_alive;
        unsigned long long lh = (unsigned long long)l_hash;
        MPI_Reduce(&la, &global_alive, 1, MPI_UNSIGNED_LONG_LONG, MPI_SUM,  0, MPI_COMM_WORLD);
        MPI_Reduce(&lh, &global_hash,  1, MPI_UNSIGNED_LONG_LONG, MPI_BXOR, 0, MPI_COMM_WORLD);
    }

    if (rank == 0) {
        if (cfg.csv) {
            if (cfg.verify) {
                printf("nonblocking,%d,%d,%d,%s,%.9f,%.9f,%llu,%016llx\n",
                       size, n, cfg.iters, cfg.pattern_name, total_time, avg_iter_time,
                       global_alive, global_hash);
            } else {
                printf("nonblocking,%d,%d,%d,%s,%.9f,%.9f,,\n",
                       size, n, cfg.iters, cfg.pattern_name, total_time, avg_iter_time);
            }
        } else {
            printf("[nonblocking] N=%d iters=%d pattern=%s procs=%d total=%.6f s avg_iter=%.6f ms",
                   n, cfg.iters, cfg.pattern_name, size, total_time, avg_iter_time * 1e3);
            if (cfg.verify) {
                printf(" alive=%llu hash=%016llx", global_alive, global_hash);
            }
            printf("\n");
        }
    }

    gol_mpi_pgm_free(&pgm);
    free(cur);
    free(next);
    MPI_Finalize();
    return 0;
}
