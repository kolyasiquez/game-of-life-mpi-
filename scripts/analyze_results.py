#!/usr/bin/env python3
"""
Analyze Game of Life MPI benchmark CSV results.
Computes median iteration times, speedup S(p) = T_serial / T(p),
and efficiency E(p) = S(p) / p, then generates:
  - Markdown tables (results/tables.md)
  - Speedup & Efficiency charts per N with 2 curves (MPI_Sendrecv vs Latency Hiding)
"""

import argparse
import csv
import os
import statistics
from collections import defaultdict


def load_benchmarks(csv_path):
    # grouped[(N, method, procs)] -> list of avg_iter_sec
    grouped = defaultdict(list)
    meta = {}
    with open(csv_path, "r", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        for row in reader:
            method = row["method"].strip()
            procs = int(row["procs"])
            n = int(row["N"])
            iters = int(row["iters"])
            avg_iter = float(row["avg_iter_sec"])
            grouped[(n, method, procs)].append(avg_iter)
            meta[n] = (iters, row["pattern"].strip())
    return grouped, meta


def aggregate_medians(grouped):
    # med[N][method][procs] = median avg_iter_sec
    med = defaultdict(lambda: defaultdict(dict))
    for (n, method, procs), vals in grouped.items():
        med[n][method][procs] = statistics.median(vals)
    return med


def write_markdown_tables(med, meta, out_path):
    lines = []
    lines.append("# Wyniki badań eksperymentalnych (tabele)\n")
    lines.append(
        "Wszystkie czasy to **mediana średniego czasu jednej iteracji** "
        "(czas całkowity dzielony przez liczbę iteracji, z wyłączonym zapisem PGM).\n"
    )

    for n in sorted(med.keys()):
        iters, pattern = meta[n]
        t_ser = med[n].get("serial", {}).get(1, None)
        sr_map = med[n].get("sendrecv", {})
        nb_map = med[n].get("nonblocking", {})
        all_procs = sorted(set(sr_map.keys()) | set(nb_map.keys()))

        lines.append(f"## Plansza $N = {n} \\times {n}$ (iteracje: {iters}, wzorzec: `{pattern}`)\n")
        if t_ser is not None:
            lines.append(
                f"- Czas wersji szeregowej ($p = 1$): **$T_1 = {t_ser * 1e3:.4f}$ ms/iterację** "
                f"(łącznie `{t_ser * iters:.4f} s`)\n"
            )
        else:
            lines.append("- *Brak pomiaru bazowego wersji szeregowej dla tego N.*\n")

        lines.append(
            "| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | "
            "$S_{\\text{sendrecv}}(p)$ | $S_{\\text{nonblocking}}(p)$ | "
            "$E_{\\text{sendrecv}}(p)$ | $E_{\\text{nonblocking}}(p)$ |"
        )
        lines.append("|---:|---:|---:|---:|---:|---:|---:|")

        for p in all_procs:
            t_sr = sr_map.get(p)
            t_nb = nb_map.get(p)

            s_sr = (t_ser / t_sr) if (t_ser and t_sr) else None
            s_nb = (t_ser / t_nb) if (t_ser and t_nb) else None
            e_sr = (s_sr / p) if s_sr is not None else None
            e_nb = (s_nb / p) if s_nb is not None else None

            fmt_ms = lambda v: f"{v * 1e3:.4f}" if v is not None else "—"
            fmt_s = lambda v: f"{v:.3f}" if v is not None else "—"
            fmt_e = lambda v: f"{v:.3f} ({v * 100:.1f}%)" if v is not None else "—"

            lines.append(
                f"| {p} | {fmt_ms(t_sr)} | {fmt_ms(t_nb)} | "
                f"{fmt_s(s_sr)} | {fmt_s(s_nb)} | {fmt_e(e_sr)} | {fmt_e(e_nb)} |"
            )

        lines.append("")

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))
    print(f"Saved Markdown tables to {out_path}")
    return "\n".join(lines)


def update_report(report_path, med, meta, out_dir):
    start_marker = "<!-- BENCHMARK_RESULTS_START -->"
    end_marker = "<!-- BENCHMARK_RESULTS_END -->"

    with open(report_path, "r", encoding="utf-8") as f:
        content = f.read()

    if start_marker not in content or end_marker not in content:
        print(f"Warning: markers not found in {report_path}; skipping report update.")
        return

    sections = []
    for n in sorted(med.keys()):
        iters, pattern = meta[n]
        t_ser = med[n].get("serial", {}).get(1, None)
        sr_map = med[n].get("sendrecv", {})
        nb_map = med[n].get("nonblocking", {})
        all_procs = sorted(set(sr_map.keys()) | set(nb_map.keys()))

        sections.append(f"### Plansza $N = {n} \\times {n}$ ({iters} iteracji, wzorzec `{pattern}`)\n")
        if t_ser is not None:
            sections.append(
                f"Czas bazowy wersji szeregowej ($p = 1$): **$T_1 = {t_ser * 1e3:.4f}$ ms/iterację** "
                f"(czas całkowity: `{t_ser * iters:.4f} s`).\n"
            )

        sections.append(
            "| Rdzenie ($p$) | `MPI_Sendrecv` [ms/iter] | `Latency Hiding` [ms/iter] | "
            "$S_{\\text{sendrecv}}(p)$ | $S_{\\text{nonblocking}}(p)$ | "
            "$E_{\\text{sendrecv}}(p)$ | $E_{\\text{nonblocking}}(p)$ |"
        )
        sections.append("|---:|---:|---:|---:|---:|---:|---:|")

        for p in all_procs:
            t_sr = sr_map.get(p)
            t_nb = nb_map.get(p)
            s_sr = (t_ser / t_sr) if (t_ser and t_sr) else None
            s_nb = (t_ser / t_nb) if (t_ser and t_nb) else None
            e_sr = (s_sr / p) if s_sr is not None else None
            e_nb = (s_nb / p) if s_nb is not None else None

            fmt_ms = lambda v: f"{v * 1e3:.4f}" if v is not None else "—"
            fmt_s = lambda v: f"{v:.3f}" if v is not None else "—"
            fmt_e = lambda v: f"{v:.3f} ({v * 100:.1f}%)" if v is not None else "—"

            sections.append(
                f"| {p} | {fmt_ms(t_sr)} | {fmt_ms(t_nb)} | "
                f"{fmt_s(s_sr)} | {fmt_s(s_nb)} | {fmt_e(e_sr)} | {fmt_e(e_nb)} |"
            )

        rel_dir = os.path.relpath(out_dir, os.path.dirname(os.path.abspath(report_path))).replace("\\", "/")
        sections.append("")
        sections.append(f"![Przyspieszenie N={n}]({rel_dir}/speedup_N{n}.png)")
        sections.append(f"![Wydajność N={n}]({rel_dir}/efficiency_N{n}.png)")
        sections.append("")

    replacement = f"{start_marker}\n" + "\n".join(sections) + f"\n{end_marker}"
    before = content.split(start_marker, 1)[0]
    after = content.split(end_marker, 1)[1]
    with open(report_path, "w", encoding="utf-8") as f:
        f.write(before + replacement + after)
    print(f"Updated {report_path} with tables and chart links.")


def generate_plots(med, meta, out_dir):
    try:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
    except ImportError:
        print("Warning: matplotlib is not installed; skipping PNG chart generation.")
        print("Install with: pip install matplotlib")
        return

    for n in sorted(med.keys()):
        t_ser = med[n].get("serial", {}).get(1, None)
        if t_ser is None:
            print(f"Skipping plots for N={n}: missing serial baseline.")
            continue

        sr_map = med[n].get("sendrecv", {})
        nb_map = med[n].get("nonblocking", {})
        procs_sr = sorted(sr_map.keys())
        procs_nb = sorted(nb_map.keys())
        all_procs = sorted(set(procs_sr) | set(procs_nb))
        if not all_procs:
            continue

        s_sr = [t_ser / sr_map[p] for p in procs_sr]
        s_nb = [t_ser / nb_map[p] for p in procs_nb]
        e_sr = [(t_ser / sr_map[p]) / p for p in procs_sr]
        e_nb = [(t_ser / nb_map[p]) / p for p in procs_nb]

        iters, pattern = meta[n]

        # 1. Speedup plot (2 curves: Sendrecv vs Latency Hiding)
        fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
        if procs_sr:
            ax.plot(procs_sr, s_sr, marker="o", linewidth=2, label="MPI_Sendrecv")
        if procs_nb:
            ax.plot(procs_nb, s_nb, marker="s", linewidth=2, label="Latency Hiding (Isend/Irecv)")
        ax.plot(all_procs, all_procs, linestyle="--", color="gray", alpha=0.6, label="Przyspieszenie idealne S(p) = p")

        ax.set_title(f"Przyspieszenie S(p) — Gra w życie (N = {n}×{n}, {iters} iteracji)")
        ax.set_xlabel("Liczba rdzeni / procesów MPI (p)")
        ax.set_ylabel("Przyspieszenie S(p) = T_szeregowy / T(p)")
        ax.set_xticks(all_procs)
        ax.grid(True, linestyle=":", alpha=0.6)
        ax.legend()
        fig.tight_layout()
        speedup_path = os.path.join(out_dir, f"speedup_N{n}.png")
        fig.savefig(speedup_path)
        plt.close(fig)
        print(f"Saved {speedup_path}")

        # 2. Efficiency plot (2 curves: Sendrecv vs Latency Hiding)
        fig, ax = plt.subplots(figsize=(8, 5), dpi=150)
        if procs_sr:
            ax.plot(procs_sr, e_sr, marker="o", linewidth=2, label="MPI_Sendrecv")
        if procs_nb:
            ax.plot(procs_nb, e_nb, marker="s", linewidth=2, label="Latency Hiding (Isend/Irecv)")
        ax.axhline(1.0, linestyle="--", color="gray", alpha=0.6, label="Wydajność idealna E(p) = 1.0")

        ax.set_title(f"Wydajność E(p) — Gra w życie (N = {n}×{n}, {iters} iteracji)")
        ax.set_xlabel("Liczba rdzeni / procesów MPI (p)")
        ax.set_ylabel("Wydajność E(p) = S(p) / p")
        ax.set_xticks(all_procs)
        ax.set_ylim(0, max(1.15, max(e_sr + e_nb + [1.0]) * 1.1))
        ax.grid(True, linestyle=":", alpha=0.6)
        ax.legend()
        fig.tight_layout()
        eff_path = os.path.join(out_dir, f"efficiency_N{n}.png")
        fig.savefig(eff_path)
        plt.close(fig)
        print(f"Saved {eff_path}")


def main():
    parser = argparse.ArgumentParser(description="Analyze Game of Life MPI benchmarks.")
    parser.add_argument("--input", "-i", default="results/benchmarks.csv", help="Input CSV file")
    parser.add_argument("--out-dir", "-o", default="results", help="Output directory for tables and plots")
    parser.add_argument("--update-report", default=None, help="Optional path to raport.md to auto-populate tables/charts")
    args = parser.parse_args()

    os.makedirs(args.out_dir, exist_ok=True)
    grouped, meta = load_benchmarks(args.input)
    med = aggregate_medians(grouped)

    tables_path = os.path.join(args.out_dir, "tables.md")
    write_markdown_tables(med, meta, tables_path)
    generate_plots(med, meta, args.out_dir)
    if args.update_report:
        update_report(args.update_report, med, meta, args.out_dir)


if __name__ == "__main__":
    main()
