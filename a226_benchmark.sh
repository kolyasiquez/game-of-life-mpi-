#!/bin/bash
#SBATCH --job-name=gol_mpi_a226
#SBATCH -n 64
#SBATCH -o gol_bench_%j.out
#SBATCH -e gol_bench_%j.err
#SBATCH --time=00:45:00

# ==============================================================================
# Skrypt benchmarkowy dla klastra w sali A226 (mordor3.wi.pb.edu.pl)
# - 16 wezlow x 8 rdzeni P = maks. 128 rdzeni
# - Bez Pythona: czysty bash + awk, wyniki jako CSV + tabela tekstowa
# - Pamietaj: uruchom z wlasnego katalogu w /srv/grid/or/<twoj_katalog>/
# ==============================================================================

set -euo pipefail

# --- PARAMETRY DO EWENTUALNEJ ZMIANY ---
# Uwaga: max wartosc w PROCS nie moze byc wieksza niz liczba w #SBATCH -n powyzej!
SIZES="2048 4096 8192"
PROCS="8 16 24 32 48 64"
ITERS=500
PATTERN="random"
REPEATS=3
MPIRUN="mpirun"

OUT_DIR="results"
OUT_CSV="${OUT_DIR}/benchmarks.csv"
OUT_TXT="${OUT_DIR}/summary.txt"

mkdir -p "${OUT_DIR}"

log() {
    echo "[$(date +%H:%M:%S)] $*"
}

log "=== Informacje o zadaniu SLURM ==="
log "Host glowny : $(hostname)"
log "Katalog     : $(pwd)"
log "SLURM_NTASKS: ${SLURM_NTASKS:-brak}"
log "Wezly       : ${SLURM_JOB_NODELIST:-lokalnie}"
echo ""

# 1. Kompilacja wszystkich 3 programow (gcc + mpicc)
log "=== [Krok 1/4] Kompilacja (make clean && make all) ==="
make clean && make all
echo ""

# 2. Krotka weryfikacja poprawnosci (serial vs sendrecv vs nonblocking)
log "=== [Krok 2/4] Weryfikacja poprawnosci (N=101, iters=50, p=4) ==="
SER_CHK=$(./bin/gol_serial -n 101 -i 50 -p random --verify --csv)
SR_CHK=$(${MPIRUN} -n 4 ./bin/gol_mpi_sendrecv -n 101 -i 50 -p random --verify --csv)
NB_CHK=$(${MPIRUN} -n 4 ./bin/gol_mpi_nonblocking -n 101 -i 50 -p random --verify --csv)

SER_HASH=$(echo "${SER_CHK}" | awk -F',' '{print $8":"$9}')
SR_HASH=$(echo "${SR_CHK}"  | awk -F',' '{print $8":"$9}')
NB_HASH=$(echo "${NB_CHK}"  | awk -F',' '{print $8":"$9}')

log "  serial      alive:hash = ${SER_HASH}"
log "  sendrecv    alive:hash = ${SR_HASH}"
log "  nonblocking alive:hash = ${NB_HASH}"

if [ "${SER_HASH}" != "${SR_HASH}" ] || [ "${SER_HASH}" != "${NB_HASH}" ]; then
    log "BLAD: Rozne sumy kontrolne! Przerywam benchmark." >&2
    exit 1
fi
log "OK: Wszystkie 3 wersje daja identyczny wynik bit-w-bit."
echo ""

# 3. Pomiary wydajnosciowe -> CSV
echo "method,procs,N,iters,pattern,run_idx,total_sec,avg_iter_sec" > "${OUT_CSV}"

NUM_SIZES=$(echo ${SIZES} | wc -w)
NUM_PROCS=$(echo ${PROCS} | wc -w)
TOTAL_RUNS=$(( NUM_SIZES * REPEATS * (1 + 2 * NUM_PROCS) ))
CUR_RUN=0

run_and_log() {
    local run_idx="$1"
    local label="$2"
    shift 2
    CUR_RUN=$(( CUR_RUN + 1 ))
    printf "[%s] (%3d/%3d) Start: %s ... " "$(date +%H:%M:%S)" "${CUR_RUN}" "${TOTAL_RUNS}" "${label}"
    local line total_s
    line=$("$@")
    total_s=$(echo "${line}" | awk -F',' '{printf "%.3f", $6}')
    echo "OK (${total_s} s)"
    echo "${line}" | awk -F',' -v r="${run_idx}" 'BEGIN{OFS=","} {print $1,$2,$3,$4,$5,r,$6,$7}' >> "${OUT_CSV}"
}

log "=== [Krok 3/4] Start pomiarow (lacznie ${TOTAL_RUNS} uruchomien) ==="

for N in ${SIZES}; do
    echo ""
    log "--- Plansza N=${N}, iters=${ITERS}, pattern=${PATTERN} ---"

    # Wersja szeregowa (p=1)
    for r in $(seq 1 "${REPEATS}"); do
        run_and_log "${r}" "serial      N=${N} p=1   run=${r}/${REPEATS}" \
            ./bin/gol_serial -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv
    done

    # Wersje rownolegle (sendrecv i nonblocking)
    for p in ${PROCS}; do
        for r in $(seq 1 "${REPEATS}"); do
            run_and_log "${r}" "sendrecv    N=${N} p=${p}  run=${r}/${REPEATS}" \
                ${MPIRUN} -n "${p}" ./bin/gol_mpi_sendrecv -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv

            run_and_log "${r}" "nonblocking N=${N} p=${p}  run=${r}/${REPEATS}" \
                ${MPIRUN} -n "${p}" ./bin/gol_mpi_nonblocking -n "${N}" -i "${ITERS}" -p "${PATTERN}" --csv
        done
    done
done

echo ""
log "=== [Krok 4/4] Generowanie tabeli podsumowania ==="

# 4. Podsumowanie tekstowe (mediana czasu iteracji, przyspieszenie S(p), wydajnosc E(p)) - czysty AWK
awk -F',' -v sizes="${SIZES}" -v procs="${PROCS}" '
NR == 1 { next }
{
    key = $1 "|" $3 "|" $2
    cnt[key]++
    vals[key, cnt[key]] = $8 + 0.0
}
function median(k,   n, i, j, tmp, a) {
    n = cnt[k]
    if (n == 0) return -1
    for (i = 1; i <= n; i++) a[i] = vals[k, i]
    for (i = 1; i <= n; i++) {
        for (j = i + 1; j <= n; j++) {
            if (a[j] < a[i]) { tmp = a[i]; a[i] = a[j]; a[j] = tmp }
        }
    }
    if (n % 2 == 1) return a[(n + 1) / 2]
    return (a[n / 2] + a[n / 2 + 1]) / 2.0
}
END {
    ns = split(sizes, S, " ")
    np = split(procs, P, " ")

    print "============================================================================================="
    print "WYNIKI BENCHMARKU (mediana z powtorzen)"
    print "S(p) = T_serial / T_parallel   |   E(p) = S(p) / p"
    print "============================================================================================="

    for (si = 1; si <= ns; si++) {
        N = S[si]
        t_ser = median("serial|" N "|1")
        printf "\n--- Plansza N = %s x %s  |  Serial (p=1): %.4f ms/iter ---\n", N, N, t_ser * 1000.0
        printf "%-6s | %-15s | %-15s | %-10s | %-10s | %-10s | %-10s\n", \
               "p", "sendrecv [ms]", "nonblock [ms]", "S_sendrecv", "S_nonblock", "E_sendrecv", "E_nonblock"
        printf "-------+-----------------+-----------------+------------+------------+------------+-----------\n"

        for (pi = 1; pi <= np; pi++) {
            p = P[pi]
            t_sr = median("sendrecv|" N "|" p)
            t_nb = median("nonblocking|" N "|" p)
            s_sr = (t_sr > 0) ? (t_ser / t_sr) : 0
            s_nb = (t_nb > 0) ? (t_ser / t_nb) : 0
            e_sr = s_sr / p
            e_nb = s_nb / p
            printf "%-6s | %15.4f | %15.4f | %10.2f | %10.2f | %9.1f%% | %9.1f%%\n", \
                   p, t_sr * 1000.0, t_nb * 1000.0, s_sr, s_nb, e_sr * 100.0, e_nb * 100.0
        }
    }
    print ""
}
' "${OUT_CSV}" | tee "${OUT_TXT}"

echo "Gotowe!"
echo "Surowe dane CSV : ${OUT_CSV}"
echo "Tabela wynikow  : ${OUT_TXT}"
