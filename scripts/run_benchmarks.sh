#!/usr/bin/env bash
set -euo pipefail

# Configurable benchmark parameters (override via environment variables)
SIZES="${SIZES:-2048 4096 8192}"
PROCS="${PROCS:-8 16 24 32 48 64}"
ITERS="${ITERS:-500}"
PATTERN="${PATTERN:-random}"
REPEATS="${REPEATS:-3}"
MPIRUN="${MPIRUN:-mpiexec}"
MPI_EXTRA_FLAGS="${MPI_EXTRA_FLAGS:-}"
OUT_CSV="${OUT_CSV:-results/benchmarks.csv}"

mkdir -p "$(dirname "${OUT_CSV}")"

echo "method,procs,N,iters,pattern,run_idx,total_sec,avg_iter_sec" > "${OUT_CSV}"

run_and_log() {
    local run_idx="$1"
    shift
    local line
    line=$("$@")
    # Program CSV format: method,procs,N,iters,pattern,total_sec,avg_iter_sec,alive,hash
    echo "${line}" | awk -F',' -v r="${run_idx}" 'BEGIN{OFS=","} {print $1,$2,$3,$4,$5,r,$6,$7}' >> "${OUT_CSV}"
}

for N in ${SIZES}; do
    echo "=== Benchmarking N=${N}, iters=${ITERS}, pattern=${PATTERN} ==="

    # 1. Serial baseline (PGM output disabled by default)
    for r in $(seq 1 "${REPEATS}"); do
        echo "  [serial] p=1 run=${r}/${REPEATS}"
        run_and_log "${r}" ./bin/gol_serial -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv
    done

    # 2. Parallel MPI runs for configured core counts
    for p in ${PROCS}; do
        for r in $(seq 1 "${REPEATS}"); do
            echo "  [sendrecv] p=${p} run=${r}/${REPEATS}"
            # shellcheck disable=SC2086
            run_and_log "${r}" ${MPIRUN} ${MPI_EXTRA_FLAGS} -n "${p}" \
                ./bin/gol_mpi_sendrecv -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv

            echo "  [nonblocking] p=${p} run=${r}/${REPEATS}"
            # shellcheck disable=SC2086
            run_and_log "${r}" ${MPIRUN} ${MPI_EXTRA_FLAGS} -n "${p}" \
                ./bin/gol_mpi_nonblocking -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv
        done
    done
done

echo ""
echo "Benchmarks complete. Saved to ${OUT_CSV}"
echo "Generate tables and charts with: python3 scripts/analyze_results.py --input ${OUT_CSV}"
