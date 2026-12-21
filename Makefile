CC      ?= gcc
MPICC   ?= mpicc
CFLAGS  ?= -O3 -Wall -Wextra -Wpedantic -std=c11 -D_POSIX_C_SOURCE=200809L

BIN_DIR := bin
SRC_DIR := src

TARGETS := $(BIN_DIR)/gol_serial $(BIN_DIR)/gol_mpi_sendrecv $(BIN_DIR)/gol_mpi_nonblocking

.PHONY: all clean verify movie help

all: $(TARGETS)

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(BIN_DIR)/gol_serial: $(SRC_DIR)/gol_serial.c $(SRC_DIR)/gol_common.h | $(BIN_DIR)
	$(CC) $(CFLAGS) -o $@ $<

$(BIN_DIR)/gol_mpi_sendrecv: $(SRC_DIR)/gol_mpi_sendrecv.c $(SRC_DIR)/gol_common.h $(SRC_DIR)/gol_mpi_io.h | $(BIN_DIR)
	$(MPICC) $(CFLAGS) -o $@ $<

$(BIN_DIR)/gol_mpi_nonblocking: $(SRC_DIR)/gol_mpi_nonblocking.c $(SRC_DIR)/gol_common.h $(SRC_DIR)/gol_mpi_io.h | $(BIN_DIR)
	$(MPICC) $(CFLAGS) -o $@ $<

verify: all
	bash scripts/verify.sh

movie: all
	mkdir -p frames_T frames_rpentomino media
	mpiexec -n 4 $(BIN_DIR)/gol_mpi_nonblocking -n 200 -i 300 -p T -f 1 -o frames_T
	python3 scripts/make_movie.py --input frames_T --output media/gol_T.mp4 --fps 20 --scale 3
	mpiexec -n 4 $(BIN_DIR)/gol_mpi_nonblocking -n 200 -i 400 -p rpentomino -f 1 -o frames_rpentomino
	python3 scripts/make_movie.py --input frames_rpentomino --output media/gol_rpentomino.mp4 --fps 25 --scale 3

clean:
	rm -rf $(BIN_DIR) frames frames_T frames_rpentomino verify_tmp

help:
	@echo "Targets:"
	@echo "  make all      - Compile serial, MPI_Sendrecv, and Latency-Hiding binaries"
	@echo "  make verify   - Run bit-for-bit correctness & MPI-IO PGM comparison tests"
	@echo "  make movie    - Generate sample PGM frames via MPI-IO and encode MP4 movies"
	@echo "  make clean    - Remove binaries and temporary directories"
