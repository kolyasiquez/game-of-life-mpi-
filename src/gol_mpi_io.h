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
    if (w->header_len <= 0 || w->header_len >= (int)sizeof(w->header)) {
        return -1;
    }

    w->pixel_buf = (uint8_t *)malloc((size_t)local_rows * (size_t)n);
    if (!w->pixel_buf) {
        return -1;
    }

    /* Define 2D subarray filetype representing this rank's contiguous strip of rows */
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
    /* Pack internal cells (skipping ghost rows and ghost columns) to 0/255 grayscale */
    for (int lr = 1; lr <= w->local_rows; ++lr) {
        const uint8_t *src = grid + (size_t)lr * (size_t)stride + 1;
        uint8_t *dst = w->pixel_buf + (size_t)(lr - 1) * (size_t)w->n;
        for (int c = 0; c < w->n; ++c) {
            dst[c] = src[c] ? 255U : 0U;
        }
    }

    MPI_File fh;
    int err = MPI_File_open(comm, path,
                            MPI_MODE_CREATE | MPI_MODE_WRONLY,
                            MPI_INFO_NULL, &fh);
    if (err != MPI_SUCCESS) {
        return -1;
    }

    /* Ensure exact file size (clears trailing bytes if overwriting an older file) */
    MPI_Offset total_bytes = (MPI_Offset)w->header_len + (MPI_Offset)w->n * (MPI_Offset)w->n;
    MPI_File_set_size(fh, total_bytes);

    /* Collective header write: rank 0 writes the ASCII P5 header, other ranks write 0 bytes */
    MPI_File_write_at_all(fh, 0,
                          w->header, (w->rank == 0) ? w->header_len : 0,
                          MPI_CHAR, MPI_STATUS_IGNORE);

    /* Set collective file view starting immediately after the PGM header */
    MPI_File_set_view(fh, (MPI_Offset)w->header_len,
                      MPI_UNSIGNED_CHAR, w->filetype,
                      "native", MPI_INFO_NULL);

    /* Collective parallel write of each rank's non-overlapping row strip */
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

#endif /* GOL_MPI_IO_H */
