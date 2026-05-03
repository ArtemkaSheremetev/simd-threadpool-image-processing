import json
import os
import subprocess
import sys

def maybe_rerun_in_venv():
    current_prefix = os.path.abspath(sys.prefix)
    candidates = [
        os.path.abspath(".venv/bin/python3"),
        os.path.abspath("venv/bin/python3"),
    ]

    for candidate in candidates:
        if not os.path.exists(candidate):
            continue

        venv_prefix = os.path.abspath(os.path.dirname(os.path.dirname(candidate)))
        if current_prefix == venv_prefix:
            return

        os.execv(candidate, [candidate, *sys.argv])


maybe_rerun_in_venv()

try:
    import matplotlib.pyplot as plt
    import numpy as np
    import pandas as pd
except ModuleNotFoundError as exc:
    missing = exc.name or "required package"
    print(f"Missing Python package: {missing}", file=sys.stderr)
    print("Install dependencies with one of the following commands:", file=sys.stderr)
    print("  python3 -m pip install pandas matplotlib numpy", file=sys.stderr)
    print("or create a virtual environment:", file=sys.stderr)
    print("  python3 -m venv .venv", file=sys.stderr)
    print("  source .venv/bin/activate", file=sys.stderr)
    print("  pip install pandas matplotlib numpy", file=sys.stderr)
    raise SystemExit(1)


TIME_TO_MS = {
    "ns": 1e-6,
    "us": 1e-3,
    "ms": 1.0,
    "s": 1e3,
}


def infer_pixels(method, bench):
    bytes_per_call = bench.get("B/call")
    if bytes_per_call is None:
        return None

    if method.endswith("8"):
        return int(round(float(bytes_per_call) / 4.0))
    if method.endswith("11"):
        return int(round(float(bytes_per_call) / 7.0))
    return None


def to_ms(value, unit):
    if value is None or unit not in TIME_TO_MS:
        return None
    return float(value) * TIME_TO_MS[unit]


def classify_images(image_pixels):
    if not image_pixels:
        return [], []

    ordered = sorted(image_pixels.items(), key=lambda item: (item[1], item[0]))
    mid = max(1, len(ordered) // 2)

    small = [name for name, _ in ordered[:mid]]
    large = [name for name, _ in ordered[mid:]]

    if not large:
        large = small.copy()

    return small, large


def plot_time_all(df_src, base_methods, thread_method, out_png):
    plt.figure(figsize=(11, 5))

    base_df = df_src[df_src["method"].isin(base_methods)]
    if not base_df.empty:
        pivot_base = base_df.pivot(index="image", columns="method", values="time_ms").sort_index()
        for method in base_methods:
            if method in pivot_base.columns:
                plt.plot(
                    pivot_base.index,
                    pivot_base[method],
                    marker="o",
                    linewidth=2,
                    label=method,
                )

    threads_df = df_src[(df_src["method"] == thread_method) & df_src["n"].notna()]
    if not threads_df.empty:
        pivot_thr = threads_df.pivot(index="image", columns="n", values="time_ms").sort_index()
        for n in sorted(pivot_thr.columns):
            plt.plot(
                pivot_thr.index,
                pivot_thr[n],
                marker="o",
                linestyle="--",
                label=f"{thread_method}(n={int(n)})",
            )

    plt.xlabel("Image")
    plt.ylabel("Time (ms)")
    plt.title(f"{thread_method}: Time comparison")
    plt.legend(fontsize=9)
    plt.tight_layout()
    plt.savefig(out_png, dpi=200)
    plt.close()


def plot_throughput_all(df_src, base_methods, thread_method, out_png):
    base_df = df_src[df_src["method"].isin(base_methods)].copy()
    thr_df = df_src[(df_src["method"] == thread_method) & df_src["n"].notna()].copy()

    if base_df.empty and thr_df.empty:
        print(f"[warn] no data for {thread_method} in this group")
        return

    pivot_base = None
    if not base_df.empty:
        pivot_base = base_df.pivot(index="image", columns="method", values="bytes_per_second").sort_index()

    pivot_thr = None
    if not thr_df.empty:
        pivot_thr = thr_df.pivot(index="image", columns="n", values="bytes_per_second").sort_index()

    images = None
    if pivot_base is not None:
        images = pivot_base.index
    if images is None and pivot_thr is not None:
        images = pivot_thr.index
    if images is None or len(images) == 0:
        print(f"[warn] no images for {thread_method} in this group")
        return

    combined = pd.DataFrame(index=images)

    if pivot_base is not None:
        for method in base_methods:
            if method in pivot_base.columns:
                combined[method] = pivot_base[method]

    if pivot_thr is not None:
        for n in sorted(pivot_thr.columns):
            combined[f"{thread_method}(n={int(n)})"] = pivot_thr[n]

    combined_mb = combined / 1e6

    labels = list(combined_mb.columns)
    x = np.arange(len(combined_mb.index))
    group_width = 0.86
    bar_w = group_width / max(1, len(labels))
    start = -group_width / 2 + bar_w / 2

    plt.figure(figsize=(12, 5))
    for i, label in enumerate(labels):
        plt.bar(x + start + i * bar_w, combined_mb[label].values, width=bar_w, label=label)

    plt.xticks(x, combined_mb.index, rotation=30, ha="right")
    plt.xlabel("Image")
    plt.ylabel("Throughput (MB/s)")
    plt.title(f"{thread_method}: Throughput comparison")
    plt.legend(fontsize=8, ncol=2)
    plt.tight_layout()
    plt.savefig(out_png, dpi=200)
    plt.close()


if len(sys.argv) < 2:
    print("Usage: python plot_benchmarks.py <results.json>")
    raise SystemExit(1)

try:
    with open(sys.argv[1], "r", encoding="utf-8") as f:
        data = json.load(f)
except FileNotFoundError:
    print(f"Results file not found: {sys.argv[1]}", file=sys.stderr)
    raise SystemExit(1)
except json.JSONDecodeError as exc:
    print(f"Invalid JSON in results file: {sys.argv[1]}", file=sys.stderr)
    print(f"JSON error: {exc}", file=sys.stderr)
    print("The benchmark output looks truncated or corrupted.", file=sys.stderr)
    print("Regenerate it with:", file=sys.stderr)
    print(
        "  ./build/lab ./images --benchmark_out=build/results.json "
        "--benchmark_out_format=json --benchmark_time_unit=ms",
        file=sys.stderr,
    )
    raise SystemExit(1)

rows = []
image_pixels = {}

for bench in data.get("benchmarks", []):
    name = bench.get("name", "")
    parts = name.split("/")

    if len(parts) < 2:
        continue

    method = parts[0]
    image = parts[1]
    time_unit = bench.get("time_unit")
    time_ms = to_ms(bench.get("real_time"), time_unit)

    n = None
    if method.startswith("threads") and len(parts) == 3:
        try:
            n = int(parts[2])
        except ValueError:
            n = None

    pixels = infer_pixels(method, bench)
    if pixels is not None:
        image_pixels[image] = pixels

    rows.append(
        {
            "method": method,
            "image": image,
            "n": n,
            "time_ms": time_ms,
            "bytes_per_second": bench.get("bytes_per_second"),
            "pixels": pixels,
        }
    )

df = pd.DataFrame(rows)
if df.empty:
    print("No benchmark rows found in JSON.")
    raise SystemExit(2)

small_images, large_images = classify_images(image_pixels)

df_small = df[df["image"].isin(small_images)].copy()
df_large = df[df["image"].isin(large_images)].copy()

print("Detected groups:")
print("  small:", ", ".join(small_images) if small_images else "-")
print("  large:", ", ".join(large_images) if large_images else "-")

plot_time_all(df_small, ["simple8", "intrinsic8"], "threads8", "time_8_small.png")
plot_time_all(df_small, ["simple11", "intrinsic11"], "threads11", "time_11_small.png")
plot_throughput_all(df_small, ["simple8", "intrinsic8"], "threads8", "throughput_8_small.png")
plot_throughput_all(df_small, ["simple11", "intrinsic11"], "threads11", "throughput_11_small.png")

plot_time_all(df_large, ["simple8", "intrinsic8"], "threads8", "time_8_large.png")
plot_time_all(df_large, ["simple11", "intrinsic11"], "threads11", "time_11_large.png")
plot_throughput_all(df_large, ["simple8", "intrinsic8"], "threads8", "throughput_8_large.png")
plot_throughput_all(df_large, ["simple11", "intrinsic11"], "threads11", "throughput_11_large.png")

print("Saved:")
print("  time_8_small.png, time_11_small.png, throughput_8_small.png, throughput_11_small.png")
print("  time_8_large.png, time_11_large.png, throughput_8_large.png, throughput_11_large.png")
