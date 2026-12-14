#!/usr/bin/env python3
"""Plot ADC event displays from protodqm_dump_adc output.

Usage: protodqm_plot_adc.py DUMP_DIR [METADATA.json ...] [-o OUTPUT_DIR] [--cmap NAME]
       protodqm_plot_adc.py DUMP_DIR --raw [--vmin MIN] [--vmax MAX] [--cmap NAME]

Colour maps not bundled with matplotlib come from the `cmap` package catalog (`pip install cmap`),
imported only when one of them is requested.
"""

import argparse
import json
from pathlib import Path
import sys

import matplotlib
import numpy as np

matplotlib.use("Agg")
import matplotlib.pyplot as plt

# The only colour maps --cmap accepts: short name -> `cmap` catalog key, None = bundled with matplotlib.
# Each also takes a "_r" suffix to reverse it, and the catalog keys themselves (e.g. "seaborn:vlag") work too.
DIVERGING = {
    "RdBu": None,
    "icefire": "seaborn:icefire",
    "vlag": "seaborn:vlag",
}
CATALOG_KEYS = {key: key for key in DIVERGING.values() if key is not None}
# Defaults used when --cmap is not given; both bundled with matplotlib.
DEFAULT_DIVERGING = "RdBu_r"
DEFAULT_RAW = "viridis"


def load_cmap(name):
    """Returns a private copy of DIVERGING colour map NAME (optionally "_r"); raises KeyError or ImportError."""
    base = name.removesuffix("_r")
    key = DIVERGING[base] if base in DIVERGING else CATALOG_KEYS[base]
    if key is None:
        return matplotlib.colormaps[name]  # The registry returns a copy and knows "_r" variants.
    try:
        from cmap import Colormap
    except ImportError as error:
        raise ImportError(f"colour map '{name}' needs the cmap package", name="cmap") from error
    cmap = Colormap(key).to_mpl()
    return cmap.reversed() if base != name else cmap


def metadata_paths(inputs):
    for path in inputs:
        if path.is_dir():
            yield from sorted(path.glob("*.json"))
        elif path.suffix == ".json":
            yield path
        else:
            print(f"{path}: expected a directory or .json file", file=sys.stderr)


def plot_adc(path, args, cmap):
    with path.open(encoding="utf-8") as metadata_file:
        metadata = json.load(metadata_file)
    n_samples = metadata["n_samples"]
    n_channels = metadata["n_channels"]
    adc = np.load(path.with_suffix(".npy"))
    if adc.shape != (n_samples, n_channels):
        raise ValueError(f"ADC shape {adc.shape} does not match {(n_samples, n_channels)}")
    data = np.ma.masked_equal(adc, -1)

    if args.raw:
        vmin, vmax = args.vmin, args.vmax
        if vmin is None or vmax is None:
            values = data.compressed()
            low, high = np.percentile(values, [1, 99]) if values.size else (0, 1)
            vmin = low if vmin is None else vmin
            vmax = high if vmax is None else vmax
        colorbar_label = "ADC"
        suffix = "_raw.png"
    else:
        data = data - np.ma.median(data, axis=0)
        clim = args.clim
        if clim is None:
            values = data.compressed()
            clim = np.percentile(np.abs(values), 99.5) if values.size else 1
        vmin, vmax = -clim, clim
        colorbar_label = "ADC - pedestal"
        suffix = ".png"

    first_channel = metadata["first_channel"]
    duration = n_samples * metadata["ticks_per_sample"] / metadata["clock_hz"] * 1e6
    title = (
        "Run {run}  record {record}.{sequence}  CRP {crp}  plane {plane_name}  "
        "({fragment_type}, {n_channels_with_data}/{n_channels} channels)"
    ).format(**metadata)
    output_dir = args.output_dir if args.output_dir is not None else path.parent
    output_dir.mkdir(parents=True, exist_ok=True)
    output = output_dir / (path.stem + suffix)

    fig, ax = plt.subplots(figsize=(12, 8), layout="constrained")
    try:
        image = ax.imshow(
            data,
            origin="lower",
            aspect="auto",
            interpolation="nearest",
            extent=[first_channel - 0.5, first_channel + n_channels - 0.5, 0, duration],
            cmap=cmap,
            vmin=vmin,
            vmax=vmax,
        )
        ax.set(xlabel="Offline channel", ylabel="Time since first sample [µs]", title=title)
        fig.colorbar(image, ax=ax, label=colorbar_label)
        fig.savefig(output, dpi=args.dpi)
    finally:
        plt.close(fig)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("inputs", nargs="+", type=Path, help="dump directories or .json files")
    parser.add_argument("-o", "--output-dir", type=Path, help="default: next to each .json")
    parser.add_argument("--raw", action="store_true", help="plot raw ADC")
    parser.add_argument("--clim", type=float, help="symmetric pedestal-subtracted color limit")
    parser.add_argument("--vmin", type=float, help="raw ADC minimum (default: 1st percentile)")
    parser.add_argument("--vmax", type=float, help="raw ADC maximum (default: 99th percentile)")
    parser.add_argument("--dpi", type=int, default=150, help="image resolution (default: 150)")
    parser.add_argument(
        "--cmap",
        metavar="NAME",
        help=f"colour map (default: {DEFAULT_DIVERGING}, or {DEFAULT_RAW} with --raw); choices: "
        f"{', '.join(DIVERGING)}, each reversible with _r; icefire and vlag need `pip install cmap`",
    )
    args = parser.parse_args()

    try:
        cmap = load_cmap(args.cmap) if args.cmap else matplotlib.colormaps[DEFAULT_RAW if args.raw else DEFAULT_DIVERGING]
    except KeyError:
        parser.error(f"unknown colour map '{args.cmap}'; choices: {', '.join(DIVERGING)} (append _r to reverse)")
    except ImportError as error:
        parser.error(f"{error}: pip install {error.name}")
    cmap.set_bad("lightgrey")

    found = written = False
    for path in metadata_paths(args.inputs):
        found = True
        try:
            output = plot_adc(path, args, cmap)
        except (OSError, ValueError, KeyError, TypeError) as error:
            print(f"{path}: {error}", file=sys.stderr)
        else:
            print(output)
            written = True
    if not found:
        print("No .json files found", file=sys.stderr)
    return 0 if written else 1


if __name__ == "__main__":
    sys.exit(main())
