#!/usr/bin/env bash

pngpath="$1"
OUT_JSON="build/results.json"

if [[ -f ".venv/bin/activate" ]]; then
    # Prefer a local virtual environment in the repository root.
    source .venv/bin/activate
elif [[ -f "venv/bin/activate" ]]; then
    source venv/bin/activate
fi

if [[ ! -f "$OUT_JSON" ]]; then
    if [[ -z "$pngpath" ]]; then
        echo "Usage: $0 <png-directory>"
        echo "Or place benchmark results into $OUT_JSON before running the script."
        exit 1
    fi

    ./build/lab "$pngpath" --benchmark_out="$OUT_JSON" --benchmark_out_format=json --benchmark_time_unit=ms
fi

if ! python3 -m json.tool "$OUT_JSON" >/dev/null 2>&1; then
    echo "Invalid benchmark results file: $OUT_JSON"
    echo "It looks truncated or corrupted."
    echo "Delete it and rerun with:"
    echo "  bash scripts/run_benchmarks.sh ./images"
    exit 1
fi

python3 scripts/plot_benchmarks.py "$OUT_JSON"
