#!/usr/bin/env bash
set -euo pipefail

MPIRUN="${MPIRUN:-mpiexec}"
MPI_EXTRA_FLAGS="${MPI_EXTRA_FLAGS:-}"

SERIAL="./bin/gol_serial"
SENDRECV="./bin/gol_mpi_sendrecv"
NONBLOCK="./bin/gol_mpi_nonblocking"

echo "=== Verification: Serial vs MPI_Sendrecv vs Latency-Hiding MPI ==="

extract_sig() {
    # Extract alive,hash columns (cols 8 and 9) from --csv --verify output
    awk -F',' '{print $8 "," $9}'
}

run_mpi() {
    local np="$1"
    shift
    # shellcheck disable=SC2086
    ${MPIRUN} ${MPI_EXTRA_FLAGS} -n "${np}" "$@"
}

# 1. Checksum verification across multiple patterns, non-divisible N, and process counts
CASES=(
    "101 120 random"
    "128 150 T"
    "97 200 glider"
    "113 180 rpentomino"
    "89 150 acorn"
)
PROCS_LIST=(1 2 3 4 7)

for tc in "${CASES[@]}"; do
    read -r N ITERS PAT <<< "${tc}"
    ref_out=$("${SERIAL}" -n "${N}" -i "${ITERS}" -p "${PAT}" --verify --csv)
    ref_sig=$(echo "${ref_out}" | extract_sig)
    echo "[REF] N=${N} iters=${ITERS} pattern=${PAT} -> alive,hash=${ref_sig}"

    for p in "${PROCS_LIST[@]}"; do
        sr_sig=$(run_mpi "${p}" "${SENDRECV}" -n "${N}" -i "${ITERS}" -p "${PAT}" --verify --csv | extract_sig)
        nb_sig=$(run_mpi "${p}" "${NONBLOCK}" -n "${N}" -i "${ITERS}" -p "${PAT}" --verify --csv | extract_sig)

        if [[ "${sr_sig}" != "${ref_sig}" ]]; then
            echo "FAIL: sendrecv mismatch for N=${N} iters=${ITERS} pat=${PAT} p=${p} (got ${sr_sig}, expected ${ref_sig})"
            exit 1
        fi
        if [[ "${nb_sig}" != "${ref_sig}" ]]; then
            echo "FAIL: nonblocking mismatch for N=${N} iters=${ITERS} pat=${PAT} p=${p} (got ${nb_sig}, expected ${ref_sig})"
            exit 1
        fi
    done
    echo "  PASS (sendrecv & nonblocking match serial for p=${PROCS_LIST[*]})"
done

# 2. Byte-for-byte MPI-IO PGM verification (including N not divisible by p)
echo ""
echo "=== Verification: Collective MPI-IO PGM Byte-for-Byte Match ==="
TMP_DIR="verify_tmp"
rm -rf "${TMP_DIR}"
mkdir -p "${TMP_DIR}/serial" "${TMP_DIR}/sendrecv" "${TMP_DIR}/nonblocking"

PGM_N=103
PGM_ITERS=20
PGM_STEP=5
PGM_P=5

"${SERIAL}" -n "${PGM_N}" -i "${PGM_ITERS}" -p T -f "${PGM_STEP}" -o "${TMP_DIR}/serial" --csv >/dev/null
run_mpi "${PGM_P}" "${SENDRECV}" -n "${PGM_N}" -i "${PGM_ITERS}" -p T -f "${PGM_STEP}" -o "${TMP_DIR}/sendrecv" --csv >/dev/null
run_mpi "${PGM_P}" "${NONBLOCK}" -n "${PGM_N}" -i "${PGM_ITERS}" -p T -f "${PGM_STEP}" -o "${TMP_DIR}/nonblocking" --csv >/dev/null

for f in "${TMP_DIR}"/serial/*.pgm; do
    base=$(basename "${f}")
    cmp -s "${f}" "${TMP_DIR}/sendrecv/${base}" || { echo "FAIL: PGM mismatch (sendrecv) on ${base}"; exit 1; }
    cmp -s "${f}" "${TMP_DIR}/nonblocking/${base}" || { echo "FAIL: PGM mismatch (nonblocking) on ${base}"; exit 1; }
done
echo "  PASS: All PGM frames (N=${PGM_N}, p=${PGM_P}) are byte-for-byte identical across serial, sendrecv, and nonblocking!"

rm -rf "${TMP_DIR}"
echo ""
echo "ALL VERIFICATION TESTS PASSED."
