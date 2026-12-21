#include "gol_common.h"

#include <inttypes.h>

static int write_pgm_serial(const char *path, const uint8_t *grid, int n, int stride, uint8_t *row_buf) {
    FILE *fp = fopen(path, "wb");
    if (!fp) {
        perror("fopen");
        return -1;
    }
    fprintf(fp, "P5\n%d %d\n255\n", n, n);
    for (int r = 1; r <= n; ++r) {
        const uint8_t *src = grid + (size_t)r * (size_t)stride + 1;
        for (int c = 0; c < n; ++c) {
            row_buf[c] = src[c] ? 255U : 0U;
        }
        if (fwrite(row_buf, 1, (size_t)n, fp) != (size_t)n) {
            perror("fwrite");
            fclose(fp);
            return -1;
        }
    }
    fclose(fp);
    return 0;
}

int main(int argc, char **argv) {
    GolConfig cfg;
    int parse_rc = gol_parse_args(argc, argv, &cfg, 1);
    if (parse_rc != 0) {
        return (parse_rc > 0) ? 0 : 1;
    }

    int n = cfg.n;
    int stride = n + 2;
    size_t grid_bytes = (size_t)(n + 2) * (size_t)stride;

    uint8_t *cur  = (uint8_t *)calloc(grid_bytes, 1);
    uint8_t *next = (uint8_t *)calloc(grid_bytes, 1);
    uint8_t *row_buf = NULL;

    if (!cur || !next) {
        fprintf(stderr, "Error: failed to allocate %zu bytes per grid\n", grid_bytes);
        free(cur);
        free(next);
        return 1;
    }

    if (cfg.save_every > 0) {
        if (gol_mkdir(cfg.out_dir) != 0) {
            fprintf(stderr, "Error: cannot create output directory '%s'\n", cfg.out_dir);
            free(cur);
            free(next);
            return 1;
        }
        row_buf = (uint8_t *)malloc((size_t)n);
        if (!row_buf) {
            fprintf(stderr, "Error: failed to allocate PGM row buffer\n");
            free(cur);
            free(next);
            return 1;
        }
    }

    gol_init_rows(cur, n, 0, n, stride, &cfg);

    char frame_path[512];
    if (cfg.save_every > 0) {
        snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, 0);
        if (write_pgm_serial(frame_path, cur, n, stride, row_buf) != 0) {
            free(row_buf);
            free(cur);
            free(next);
            return 1;
        }
    }

    double t_start = gol_wall_time();

    for (int iter = 1; iter <= cfg.iters; ++iter) {
        gol_compute_rows(cur, next, 1, n, n, stride);

        uint8_t *tmp = cur;
        cur = next;
        next = tmp;

        if (cfg.save_every > 0 && (iter % cfg.save_every == 0)) {
            snprintf(frame_path, sizeof(frame_path), "%s/frame_%06d.pgm", cfg.out_dir, iter);
            if (write_pgm_serial(frame_path, cur, n, stride, row_buf) != 0) {
                free(row_buf);
                free(cur);
                free(next);
                return 1;
            }
        }
    }

    double t_end = gol_wall_time();
    double total_time = t_end - t_start;
    double avg_iter_time = (cfg.iters > 0) ? (total_time / (double)cfg.iters) : 0.0;

    uint64_t alive = 0, hash = 0;
    if (cfg.verify) {
        gol_local_checksum(cur, n, 0, n, stride, &alive, &hash);
    }

    if (cfg.csv) {
        /* method,procs,N,iters,pattern,total_sec,avg_iter_sec,alive,hash */
        if (cfg.verify) {
            printf("serial,1,%d,%d,%s,%.9f,%.9f,%" PRIu64 ",%016" PRIx64 "\n",
                   n, cfg.iters, cfg.pattern_name, total_time, avg_iter_time, alive, hash);
        } else {
            printf("serial,1,%d,%d,%s,%.9f,%.9f,,\n",
                   n, cfg.iters, cfg.pattern_name, total_time, avg_iter_time);
        }
    } else {
        printf("[serial] N=%d iters=%d pattern=%s procs=1 total=%.6f s avg_iter=%.6f ms",
               n, cfg.iters, cfg.pattern_name, total_time, avg_iter_time * 1e3);
        if (cfg.verify) {
            printf(" alive=%" PRIu64 " hash=%016" PRIx64, alive, hash);
        }
        printf("\n");
    }

    free(row_buf);
    free(cur);
    free(next);
    return 0;
}
