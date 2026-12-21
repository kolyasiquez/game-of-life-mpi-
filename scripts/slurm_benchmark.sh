#!/usr/bin/env bash
#SBATCH --job-name=gol_mpi_bench
#SBATCH --output=results/slurm_%j.out
#SBATCH --error=results/slurm_%j.err
#SBATCH --nodes=2
#SBATCH --ntasks=64
#SBATCH --cpus-per-task=1
#SBATCH --time=00:45:00
#SBATCH --partition=standard

set -euo pipefail

# Uncomment and adjust module names for your cluster (e.g. Ares, Athena, Tryton, BEM)
# module purge
# module load gcc openmpi
# module load python

mkdir -p results
make clean && make all

# Verify correctness before measuring performance
MPIRUN="srun --mpi=pmix" bash scripts/verify.sh || MPIRUN="mpiexec" bash scripts/verify.sh

# Run full benchmark sweep (8, 16, 24, 32, 48, 64 cores across multiple N)
export SIZES="2048 4096 8192"
export PROCS="8 16 24 32 48 64"
export ITERS="500"
export REPEATS="3"
export MPIRUN="mpiexec"
export OUT_CSV="results/benchmarks.csv"

bash scripts/run_benchmarks.sh

# Generate plots, tables, and auto-update raport.md
python3 scripts/analyze_results.py --input "${OUT_CSV}" --out-dir results --update-report raport.md
