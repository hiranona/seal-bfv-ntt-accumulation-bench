#!/usr/bin/env python3

import argparse
import csv
import statistics
from collections import defaultdict
from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.ticker import FuncFormatter


ROOT = Path(__file__).resolve().parents[1]

SEAL_V412_INPUTS = {
    "prepared_plain_ntt": ROOT
    / "data"
    / "prepared_plain_ntt"
    / "seal-v4.1.2"
    / "20260528-v412-public-api-full-prepared"
    / "raw.csv",
    "prepared_plain_cipher_ntt": ROOT
    / "data"
    / "prepared_plain_cipher_ntt"
    / "seal-v4.1.2"
    / "20260528-v412-public-api-full-prepared"
    / "raw.csv",
    "ntt_accumulation_4096_8192": ROOT
    / "data"
    / "ntt_accumulation"
    / "seal-v4.1.2"
    / "20260528-v412-public-api-full-4096-8192"
    / "raw.csv",
    "ntt_accumulation_16384": ROOT
    / "data"
    / "ntt_accumulation"
    / "seal-v4.1.2"
    / "20260528-v412-public-api-full-16384"
    / "raw.csv",
}

SEAL_V432_INPUTS = {
    "prepared_plain_ntt": ROOT
    / "data"
    / "prepared_plain_ntt"
    / "seal-v4.3.2"
    / "20260528-v432-public-api-full-prepared"
    / "raw.csv",
    "prepared_plain_cipher_ntt": ROOT
    / "data"
    / "prepared_plain_cipher_ntt"
    / "seal-v4.3.2"
    / "20260528-v432-public-api-full-prepared"
    / "raw.csv",
    "ntt_accumulation_4096_8192": ROOT
    / "data"
    / "ntt_accumulation"
    / "seal-v4.3.2"
    / "20260528-v432-public-api-full-4096-8192"
    / "raw.csv",
    "ntt_accumulation_16384": ROOT
    / "data"
    / "ntt_accumulation"
    / "seal-v4.3.2"
    / "20260528-v432-public-api-full-16384"
    / "raw.csv",
}

FIGURE_NAMES = {
    "per_pair": "ntt-accumulation-per-pair-us.svg",
    "prepared": "prepared-ntt-reuse-summary.svg",
}


def read_csv(path):
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        return list(csv.DictReader(handle))


def median(values):
    return statistics.median(values)


def reduction_percent(baseline, optimized):
    return (1.0 - optimized / baseline) * 100.0


def validate_inputs(paths):
    missing = [str(path) for path in paths.values() if not path.exists()]
    if missing:
        raise FileNotFoundError("Missing result CSV files:\n  - " + "\n  - ".join(missing))
    return paths


def discover_inputs(input_set):
    if input_set == "seal-v4.3.2":
        return validate_inputs(SEAL_V432_INPUTS)
    if input_set == "seal-v4.1.2":
        return validate_inputs(SEAL_V412_INPUTS)

    return validate_inputs(SEAL_V432_INPUTS)


def default_output_dir():
    private_dir = ROOT / "docs" / "figures"
    if private_dir.exists():
        return private_dir
    return ROOT / "figures"


def load_ntt_accumulation_summary(paths):
    rows = []
    rows.extend(read_csv(paths["ntt_accumulation_4096_8192"]))
    rows.extend(read_csv(paths["ntt_accumulation_16384"]))

    grouped = defaultdict(lambda: defaultdict(list))
    for row in rows:
        key = (
            int(row["poly_modulus_degree"]),
            int(row["plain_list_size"]),
            int(row["ciphertext_list_size"]),
        )
        grouped[key][row["mode"]].append(float(row["per_pair_us"]))

    summary = []
    for key in sorted(grouped):
        modes = grouped[key]
        baseline = median(modes["normal_accumulate"])
        optimized = median(modes["ntt_accumulate"])
        degree, plain_count, cipher_count = key
        summary.append(
            {
                "degree": degree,
                "plain_count": plain_count,
                "cipher_count": cipher_count,
                "label": f"{degree}\n{plain_count}x{cipher_count}",
                "baseline_us": baseline,
                "optimized_us": optimized,
                "speedup": baseline / optimized,
                "reduction_percent": reduction_percent(baseline, optimized),
            }
        )
    return summary


def load_prepared_summary(paths, ntt_summary):
    summaries = []

    prepared_plain_rows = read_csv(paths["prepared_plain_ntt"])
    prepared_plain_reductions = paired_reductions(
        prepared_plain_rows,
        baseline_mode="normal",
        optimized_mode="prepared_plain_ntt",
        value_field="per_op_us",
        key_fields=["poly_modulus_degree", "plain_modulus", "a_terms", "b_terms", "iterations"],
    )
    summaries.append(
        {
            "label": "prepared\nplaintext NTT",
            "reduction_percent": median(prepared_plain_reductions),
        }
    )

    prepared_cipher_rows = read_csv(paths["prepared_plain_cipher_ntt"])
    prepared_cipher_reductions = paired_reductions(
        prepared_cipher_rows,
        baseline_mode="normal",
        optimized_mode="prepared_plain_cipher_ntt",
        value_field="per_op_us",
        key_fields=["poly_modulus_degree", "plain_modulus", "a_terms", "b_terms", "iterations"],
    )
    summaries.append(
        {
            "label": "prepared\nplain + cipher NTT",
            "reduction_percent": median(prepared_cipher_reductions),
        }
    )

    summaries.append(
        {
            "label": "NTT-domain\naccumulation",
            "reduction_percent": median([row["reduction_percent"] for row in ntt_summary]),
        }
    )
    return summaries


def paired_reductions(rows, baseline_mode, optimized_mode, value_field, key_fields):
    grouped = defaultdict(lambda: defaultdict(list))
    for row in rows:
        if row["mode"] not in {baseline_mode, optimized_mode}:
            continue
        key = tuple(row[field] for field in key_fields)
        grouped[key][row["mode"]].append(float(row[value_field]))

    reductions = []
    for modes in grouped.values():
        if baseline_mode not in modes or optimized_mode not in modes:
            continue
        baseline = median(modes[baseline_mode])
        optimized = median(modes[optimized_mode])
        reductions.append(reduction_percent(baseline, optimized))
    if not reductions:
        raise ValueError(f"No paired reductions for {baseline_mode} vs {optimized_mode}")
    return reductions


def apply_style():
    plt.rcParams.update(
        {
            "figure.facecolor": "#fbfaf4",
            "axes.facecolor": "#fbfaf4",
            "axes.edgecolor": "#1f2937",
            "axes.labelcolor": "#111827",
            "axes.titlecolor": "#111827",
            "xtick.color": "#374151",
            "ytick.color": "#374151",
            "font.family": "DejaVu Sans",
            "font.size": 11,
            "axes.titlesize": 17,
            "axes.titleweight": "bold",
            "axes.labelsize": 12,
            "legend.fontsize": 10,
            "svg.fonttype": "none",
        }
    )


def save_figure(fig, output_path):
    fig.savefig(output_path, format="svg", bbox_inches="tight", facecolor=fig.get_facecolor())
    plt.close(fig)


def plot_per_pair(summary, output_path):
    apply_style()
    labels = [row["label"] for row in summary]
    baseline = [row["baseline_us"] for row in summary]
    optimized = [row["optimized_us"] for row in summary]
    x = list(range(len(labels)))
    width = 0.36

    fig, ax = plt.subplots(figsize=(10.8, 6.2))
    ax.bar([v - width / 2 for v in x], baseline, width, label="baseline", color="#6b7280", edgecolor="#374151", linewidth=0.8)
    ax.bar([v + width / 2 for v in x], optimized, width, label="NTT-domain accumulation", color="#2563eb", edgecolor="#1e40af", linewidth=0.8)

    for xpos, value in zip([v - width / 2 for v in x], baseline):
        ax.text(xpos, value * 1.025, f"{value:.0f}", ha="center", va="bottom", fontsize=9, color="#111827")
    for xpos, value in zip([v + width / 2 for v in x], optimized):
        ax.text(xpos, value * 1.045, f"{value:.0f}", ha="center", va="bottom", fontsize=9, color="#111827")

    ax.set_title("BFV multiply_plain accumulation: per-pair time")
    ax.set_ylabel("median per pair (us)")
    ax.set_xlabel("poly_modulus_degree and list sizes")
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.set_ylim(0, max(baseline) * 1.18)
    ax.yaxis.set_major_formatter(FuncFormatter(lambda value, _: f"{value:,.0f}"))
    ax.grid(axis="y", color="#d1d5db", linestyle="--", linewidth=0.8, alpha=0.8)
    ax.set_axisbelow(True)
    ax.legend(loc="upper left", frameon=False)
    ax.text(
        0,
        -0.20,
        "Lower is better. Each bar is the median over 7 trials. Workload: 512 products.",
        transform=ax.transAxes,
        color="#374151",
        fontsize=10,
    )
    save_figure(fig, output_path)


def plot_prepared_summary(summary, output_path):
    apply_style()
    labels = [row["label"] for row in summary]
    reductions = [row["reduction_percent"] for row in summary]
    x = list(range(len(labels)))
    colors = ["#64748b", "#2563eb", "#1d6b57"]

    fig, ax = plt.subplots(figsize=(8.6, 5.2))
    bars = ax.bar(x, reductions, color=colors, edgecolor="#1f2937", linewidth=0.8, width=0.58)
    for bar, reduction in zip(bars, reductions):
        ax.text(
            bar.get_x() + bar.get_width() / 2,
            bar.get_height() + 1.4,
            f"{reduction:.1f}%",
            ha="center",
            va="bottom",
            fontsize=11,
            color="#111827",
            fontweight="bold",
        )

    ax.set_title("Reduction from reusing NTT-domain work")
    ax.set_ylabel("median time reduction")
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.set_ylim(0, max(reductions) * 1.22)
    ax.yaxis.set_major_formatter(FuncFormatter(lambda value, _: f"{value:.0f}%"))
    ax.grid(axis="y", color="#d1d5db", linestyle="--", linewidth=0.8, alpha=0.8)
    ax.set_axisbelow(True)
    ax.text(
        0,
        -0.24,
        "This combines different benchmark modes, so it should be read as a staged summary rather than a single workload comparison.",
        transform=ax.transAxes,
        color="#374151",
        fontsize=9.5,
    )
    save_figure(fig, output_path)


def write_summary_markdown(ntt_summary, prepared_summary, output_path, version_note=None):
    lines = [
        "# NTT accumulation summary",
        "",
    ]
    if version_note:
        lines.extend([f"> Version checked: {version_note}", ""])
    lines.extend(
        [
            "## NTT-domain accumulation",
            "",
            "| poly_modulus_degree | list sizes | baseline per pair | NTT accumulation per pair | speedup | reduction |",
            "| ---: | :--- | ---: | ---: | ---: | ---: |",
        ]
    )
    for row in ntt_summary:
        lines.append(
            f"| {row['degree']} | {row['plain_count']} x {row['cipher_count']} | "
            f"{row['baseline_us']:.3f} us | {row['optimized_us']:.3f} us | "
            f"{row['speedup']:.2f}x | {row['reduction_percent']:.1f}% |"
        )

    average_speedup = statistics.mean(row["speedup"] for row in ntt_summary)
    average_reduction = statistics.mean(row["reduction_percent"] for row in ntt_summary)
    lines.extend([
        "",
        "## Aggregate summary",
        "",
        f"- Average speedup: {average_speedup:.2f}x",
        f"- Average reduction: {average_reduction:.1f}%",
        "",
        "## Staged reduction summary",
        "",
        "| mode | median reduction |",
        "| :--- | ---: |",
    ])
    for row in prepared_summary:
        label = row["label"].replace("\n", " ")
        lines.append(f"| {label} | {row['reduction_percent']:.1f}% |")
    lines.append("")
    output_path.write_text("\n".join(lines), encoding="utf-8")


def parse_args():
    parser = argparse.ArgumentParser(description="Summarize BFV NTT accumulation benchmark results and generate SVG figures.")
    parser.add_argument(
        "--input-set",
        choices=["auto", "seal-v4.1.2", "seal-v4.3.2"],
        default="seal-v4.3.2",
        help="Which fixed result set to summarize.",
    )
    parser.add_argument("--output-dir", type=Path, default=default_output_dir(), help="Directory for generated SVG files.")
    parser.add_argument(
        "--figure-suffix",
        default="",
        help="Suffix inserted before .svg for generated figure names, e.g. '-seal-v4.3.2'.",
    )
    parser.add_argument(
        "--summary-md",
        type=Path,
        default=None,
        help="Optional markdown file for exact summary values. Defaults to <output-dir>/ntt-accumulation-summary.md.",
    )
    parser.add_argument("--version-note", default="", help="Optional version note added near the top of the summary markdown.")
    return parser.parse_args()


def main():
    args = parse_args()
    paths = discover_inputs(args.input_set)
    output_dir = args.output_dir
    output_dir.mkdir(parents=True, exist_ok=True)

    ntt_summary = load_ntt_accumulation_summary(paths)
    prepared_summary = load_prepared_summary(paths, ntt_summary)

    figure_names = {
        key: f"{Path(name).stem}{args.figure_suffix}{Path(name).suffix}"
        for key, name in FIGURE_NAMES.items()
    }

    plot_per_pair(ntt_summary, output_dir / figure_names["per_pair"])
    plot_prepared_summary(prepared_summary, output_dir / figure_names["prepared"])

    summary_path = args.summary_md if args.summary_md else output_dir / "ntt-accumulation-summary.md"
    write_summary_markdown(ntt_summary, prepared_summary, summary_path, version_note=args.version_note)

    print(f"Wrote {output_dir / figure_names['per_pair']}")
    print(f"Wrote {output_dir / figure_names['prepared']}")
    print(f"Wrote {summary_path}")


if __name__ == "__main__":
    main()
