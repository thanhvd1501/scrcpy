"""Validate and aggregate the paired host present-observer overhead experiment."""

import argparse
import json
import math
import re
import statistics
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "fixture"))
from summarize_host import FINGERPRINT, QUIET_COLLECTOR, collector_protocol, media_dimensions, num, require, verify_markers, verify_settle

NA = "N/A"
THRESHOLD_PERCENT = 3.0


def load(path):
    result = json.loads(path.read_text(encoding="utf-8"))
    require(isinstance(result, dict), "invalid capture object")
    return result


def analyze_samples(trace, metadata):
    result = subprocess.run([sys.executable, "-B", str(ROOT / "present" / "analyze.py"),
                             str(trace), "--metadata", str(metadata)],
                            capture_output=True, encoding="utf-8", timeout=30)
    require(result.returncode == 0, "present observer incomplete/invalid/lossy")
    return json.loads(result.stdout)


def fingerprint(manifest):
    client = manifest.get("client", {})
    require(client.get("complete") is True and client.get("forced") is False
            and type(client.get("exit_code")) is int and client["exit_code"] == 0,
            "client capture incomplete")
    logs = client.get("logs", {})
    result = {}
    for key in FINGERPRINT:
        value = logs.get(key)
        if key in ("width", "height"):
            require(type(value) is int and 0 < value <= 65535, f"missing measured {key}")
        else:
            require(isinstance(value, str) and re.fullmatch(r"[A-Za-z0-9_. +()/:-]{1,100}", value),
                    f"missing measured {key}")
        result[key] = value
    for row in logs.get("texture_events", []):
        require(all(row.get(key) == result[key] for key in ("width", "height", "hwdec")),
                "texture/decoder changed during capture")
    result["width"], result["height"] = media_dimensions(logs)
    for key in ("server_sha256", "exe_sha256", "clip_sha256"):
        value = manifest.get(key)
        require(isinstance(value, str) and re.fullmatch(r"[a-fA-F0-9]{64}", value),
                f"missing fingerprint {key}")
        result[key] = value.lower()
    for key in ("commit", "argv_config", "telemetry_scope"):
        value = manifest.get(key)
        require(value is not None and value != "" and value != [], f"missing {key}")
        result[key] = value
    require(result["telemetry_scope"] in ("host+android", "host-only"), "invalid telemetry scope")
    result["collector_protocol"] = collector_protocol(manifest)
    return result


def validate_manifest(path, analyze=analyze_samples):
    capture = load(path)
    run = int(re.fullmatch(r"overhead-ab-(\d{2})\.capture\.json", path.name)[1])
    require(capture.get("provenance") == "device" and capture.get("capture_mode") == "overhead-ab",
            "not a device overhead capture")
    require(capture.get("valid") is True and capture.get("present_validation") == "complete",
            "runner did not validate capture")
    require(type(capture.get("run")) is int and capture["run"] == run and 1 <= run <= 10,
            "filename/run sequence mismatch")
    pair, order = (run + 1) // 2, 1 + (run + 1) % 2
    require(type(capture.get("pair")) is int and type(capture.get("order")) is int
            and capture["pair"] == pair and capture["order"] == order,
            "wrong pair index or order")
    expected = ("off" if order == 1 else "on") if pair % 2 else ("on" if order == 1 else "off")
    require(capture.get("arm") == expected, "not alternating OFF/ON pairs")
    config = fingerprint(capture)
    validation = capture.get("trace_validation", {})
    require(validation.get("host") == ("complete" if expected == "on" else "disabled"),
            "wrong/incomplete host telemetry arm")
    android_on = expected == "on" and config["telemetry_scope"] == "host+android"
    require(validation.get("android") == ("complete" if android_on else "disabled"),
            "wrong/incomplete Android telemetry arm")
    loss = capture.get("trace_loss", {})
    for stream, enabled in (("host", expected == "on"), ("android", android_on)):
        value = loss.get(stream)
        require((type(value) is int and value == 0) if enabled else value is None,
                f"{stream} telemetry loss or invalid disabled status")
    require(all(type(row.get("run")) is int and row["run"] == run
                for row in capture.get("player_events", [])), "marker/run mismatch")
    window = [capture.get("host_start_us"), capture.get("host_stop_us")]
    phase = verify_markers(capture.get("player_events"), window)
    if config["collector_protocol"] == QUIET_COLLECTOR and config["telemetry_scope"] == "host+android":
        verify_settle(capture["player_events"])
    sample_name = f"overhead-ab-{run:02}.present.jsonl"
    require(capture.get("present_samples") == sample_name, "missing/wrong present observer file")
    trace = path.parent / sample_name
    require(trace.is_file(), "missing present observer file")
    samples = analyze(trace, path)
    require(samples.get("provenance") == "device" and samples.get("dynamic_window_us") == window,
            "present observer window/provenance mismatch")
    require(type(samples.get("host_present_samples_dropped")) is int
            and samples["host_present_samples_dropped"] == 0, "present observer loss")
    require(type(samples.get("host_present_samples_written")) is int
            and type(samples.get("frame_count")) is int
            and type(samples.get("present_gap_samples")) is int
            and samples["host_present_samples_written"] >= samples["frame_count"] > samples["present_gap_samples"] > 0,
            "invalid/missing present samples")
    require(num(samples.get("present_gap_p95_ms")) and samples["present_gap_p95_ms"] > 0,
            "missing/invalid p95 present gap")
    require(samples.get("present_is_display_latency") is False, "not host-present metric")
    # Do not expose argv, executable paths, hashes or private trace content.
    tech = {key: config[key] for key in FINGERPRINT}
    return config, {
        "run": run, "pair": pair, "order": order, "arm": expected, "valid": True,
        "full_experiment": (type(capture.get("requested_pairs")) is int
                            and capture["requested_pairs"] == 5 and capture.get("pilot") is False),
        "technical": tech, **phase,
        "collector_protocol": config["collector_protocol"],
        "present_gap_p95_ms": samples["present_gap_p95_ms"],
        "present_gap_samples": samples["present_gap_samples"],
        "frame_count": samples["frame_count"],
    }


def summarize(directory, analyze=analyze_samples):
    paths = sorted(path for path in directory.glob("overhead-ab-*.capture.json")
                   if re.fullmatch(r"overhead-ab-\d{2}\.capture\.json", path.name))
    runs, configurations = [], []
    for index, path in enumerate(paths, 1):
        try:
            config, row = validate_manifest(path, analyze)
            configurations.append(config)
        except ValueError as error:
            row = {"sequence": index, "valid": False,
                   "reason": "invalid JSON" if isinstance(error, json.JSONDecodeError) else str(error)}
        except (OSError, KeyError, TypeError, AttributeError, subprocess.SubprocessError):
            row = {"sequence": index, "valid": False, "reason": "missing/invalid capture or observer"}
        runs.append(row)
    good = [row for row in runs if row["valid"]]
    consistent = bool(configurations) and all(config == configurations[0] for config in configurations)
    protocol_coherent = bool(configurations) and all(
        config["collector_protocol"] == configurations[0]["collector_protocol"]
        for config in configurations)
    all_runs = (len(runs) == len(good) == 10 and consistent
                and all(row["full_experiment"] for row in good))
    result = {
        "scope": "host present-call cadence, not physical latency or Android-to-PC delay",
        "experiment": "present observer enabled identically in both arms",
        "repeat_count": len(runs), "valid_repeat_count": len(good),
        "consistent_configuration": consistent,
        "consistent_collector_protocol": protocol_coherent,
        "collector_protocol": configurations[0]["collector_protocol"] if protocol_coherent else NA,
        "telemetry_scope": configurations[0]["telemetry_scope"] if consistent else NA,
        "required_pairs": 5, "threshold_percent": THRESHOLD_PERCENT,
        "pairs": [], "runs": runs, "median_off_p95_ms": NA, "median_on_p95_ms": NA,
        "median_paired_change_percent": NA, "median_ratio_change_percent": NA,
        "result": "not-pass: incomplete or inconsistent",
        "image_quality": NA, "physical_input_to_display": NA,
        "android_one_way_latency": NA,
    }
    if not all_runs:
        return result
    off, on, deltas = [], [], []
    for pair in range(1, 6):
        arms = {row["arm"]: row["present_gap_p95_ms"] for row in good if row["pair"] == pair}
        if set(arms) != {"off", "on"}:
            return result
        change = 100 * (arms["on"] / arms["off"] - 1)
        result["pairs"].append({"pair": pair, "off_p95_ms": arms["off"],
                                "on_p95_ms": arms["on"], "change_percent": change})
        off.append(arms["off"])
        on.append(arms["on"])
        deltas.append(change)
    off_med, on_med = statistics.median(off), statistics.median(on)
    result["median_off_p95_ms"], result["median_on_p95_ms"] = off_med, on_med
    result["median_paired_change_percent"] = statistics.median(deltas)
    result["median_ratio_change_percent"] = 100 * (on_med / off_med - 1)
    # Require both comparisons to agree with the 3% limit; no single lucky
    # run or unpaired median can establish non-degradation by itself.
    passed = (result["median_paired_change_percent"] <= THRESHOLD_PERCENT + 1e-10
              and result["median_ratio_change_percent"] <= THRESHOLD_PERCENT + 1e-10)
    result["result"] = "pass" if passed else "not-pass: overhead above 3%"
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--json", type=Path, help="new output file (otherwise stdout)")
    args = parser.parse_args()
    if not args.directory.is_dir():
        parser.error("directory must exist")
    result = summarize(args.directory)
    encoded = json.dumps(result, indent=2, allow_nan=False) + "\n"
    if args.json:
        with args.json.open("x", encoding="utf-8") as file:
            file.write(encoded)
    else:
        print(encoded, end="")
    return 0 if result["result"] == "pass" else 2


if __name__ == "__main__":
    raise SystemExit(main())
