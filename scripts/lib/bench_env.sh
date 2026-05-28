#!/usr/bin/env bash

bench_repo_root() {
  local script_dir
  script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
  printf '%s\n' "${script_dir}"
}

bench_slugify() {
  printf '%s' "$1" | tr '[:upper:]' '[:lower:]' | sed -E 's/[^a-z0-9]+/-/g; s/^-+//; s/-+$//; s/-+/-/g'
}

bench_cpu_model() {
  lscpu | awk -F: '/Model name:/ {gsub(/^[ \t]+/, "", $2); print $2; exit}'
}

bench_hostname() {
  hostname | awk '{print $1}'
}

bench_machine_id() {
  if [[ -n "${BENCH_MACHINE_ID:-}" ]]; then
    printf '%s\n' "${BENCH_MACHINE_ID}"
    return
  fi

  local host cpu_slug
  host="$(bench_slugify "$(bench_hostname)")"
  cpu_slug="$(bench_slugify "$(bench_cpu_model)")"
  printf '%s\n' "${host}-${cpu_slug}"
}

bench_run_id() {
  if [[ -n "${BENCH_RUN_ID:-}" ]]; then
    printf '%s\n' "${BENCH_RUN_ID}"
    return
  fi

  local timestamp machine_id
  timestamp="$(date +%Y%m%d-%H%M%S)"
  machine_id="$(bench_machine_id)"
  printf '%s-%s\n' "${timestamp}" "${machine_id}"
}

bench_seal_version() {
  local seal_dir="$1"
  python3 - "$seal_dir" <<'PY'
import re
import sys
from pathlib import Path

config_path = Path(sys.argv[1]) / "SEALConfigVersion.cmake"
if not config_path.exists():
    print("unknown")
    raise SystemExit

text = config_path.read_text(encoding="utf-8", errors="ignore")
match = re.search(r'set\(PACKAGE_VERSION "([^"]+)"\)', text)
print(match.group(1) if match else "unknown")
PY
}

bench_seal_version_slug() {
  local version
  version="$(bench_seal_version "$1")"
  printf 'seal-v%s\n' "${version}"
}

bench_write_env_json() {
  local output_path="$1"
  local benchmark_name="$2"
  local run_id="$3"
  local machine_id="$4"
  local seal_dir="$5"
  local extra_json="$6"

  python3 - "$output_path" "$benchmark_name" "$run_id" "$machine_id" "$seal_dir" "$extra_json" <<'PY'
import json
import os
import platform
import re
import subprocess
import sys
from pathlib import Path

output_path, benchmark_name, run_id, machine_id, seal_dir, extra_json = sys.argv[1:7]


def run_text(*args):
    return subprocess.check_output(args, text=True).strip()


def maybe_run_text(*args):
    try:
        return run_text(*args)
    except Exception:
        return ""


def parse_lscpu():
    data = {}
    raw = maybe_run_text("lscpu")
    for line in raw.splitlines():
        if ":" not in line:
            continue
        key, value = line.split(":", 1)
        data[key.strip()] = value.strip()
    return data


def parse_cpu_flags(lscpu_data):
    flags = lscpu_data.get("Flags", "")
    if not flags:
      return []
    return [flag for flag in flags.split() if flag]


def parse_seal_version(seal_dir_value):
    config_path = Path(seal_dir_value) / "SEALConfigVersion.cmake"
    if not config_path.exists():
        return ""
    text = config_path.read_text(encoding="utf-8", errors="ignore")
    match = re.search(r'set\(PACKAGE_VERSION "([^"]+)"\)', text)
    return match.group(1) if match else ""


def parse_seal_git(source_dir_value, seal_dir_value):
    candidates = []
    if source_dir_value:
        candidates.append(Path(source_dir_value))

    seal_dir_path = Path(seal_dir_value)
    if seal_dir_path.name == "cmake":
        build_dir = seal_dir_path.parent
        candidates.append(build_dir.parent)

    for candidate in candidates:
        if not (candidate / ".git").exists():
            continue
        return {
            "source_dir": str(candidate),
            "ref": maybe_run_text("git", "-C", str(candidate), "describe", "--tags", "--always", "--dirty"),
            "commit": maybe_run_text("git", "-C", str(candidate), "rev-parse", "HEAD"),
        }

    return {
        "source_dir": source_dir_value,
        "ref": "",
        "commit": "",
    }


def parse_git_commit():
    return maybe_run_text("git", "rev-parse", "HEAD")


def parse_git_status():
    status = maybe_run_text("git", "status", "--short")
    if not status:
        return []
    return status.splitlines()


lscpu_data = parse_lscpu()
extra = json.loads(extra_json)

payload = {
    "benchmark_name": benchmark_name,
    "run_id": run_id,
    "machine_id": machine_id,
    "recorded_at": run_text("date", "-Iseconds"),
    "hostname": maybe_run_text("hostname"),
    "platform": {
        "system": platform.system(),
        "release": platform.release(),
        "version": platform.version(),
        "machine": platform.machine(),
    },
    "cpu": {
        "model_name": lscpu_data.get("Model name", ""),
        "vendor_id": lscpu_data.get("Vendor ID", ""),
        "architecture": lscpu_data.get("Architecture", ""),
        "cpu_count": lscpu_data.get("CPU(s)", ""),
        "online_cpus": lscpu_data.get("On-line CPU(s) list", ""),
        "threads_per_core": lscpu_data.get("Thread(s) per core", ""),
        "cores_per_socket": lscpu_data.get("Core(s) per socket", ""),
        "sockets": lscpu_data.get("Socket(s)", ""),
        "l1d_cache": lscpu_data.get("L1d cache", ""),
        "l1i_cache": lscpu_data.get("L1i cache", ""),
        "l2_cache": lscpu_data.get("L2 cache", ""),
        "l3_cache": lscpu_data.get("L3 cache", ""),
        "flags": parse_cpu_flags(lscpu_data),
    },
    "virtualization": {
        "hypervisor_vendor": lscpu_data.get("Hypervisor vendor", ""),
        "virtualization_type": lscpu_data.get("Virtualization type", ""),
    },
    "toolchain": {
        "gcc": maybe_run_text("g++", "--version").splitlines()[0] if maybe_run_text("g++", "--version") else "",
        "cmake": maybe_run_text("cmake", "--version").splitlines()[0] if maybe_run_text("cmake", "--version") else "",
        "python3": maybe_run_text("python3", "--version"),
    },
    "git": {
        "commit": parse_git_commit(),
        "status_short": parse_git_status(),
    },
    "seal": {
        "dir": seal_dir,
        "version": parse_seal_version(seal_dir),
        **parse_seal_git(os.environ.get("SEAL_SOURCE_DIR", ""), seal_dir),
        "use_intel_hexl": os.environ.get("SEAL_USE_INTEL_HEXL", ""),
        "cxx_flags_release": os.environ.get("SEAL_CXX_FLAGS_RELEASE", ""),
    },
    "parameters": extra,
}

Path(output_path).write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
PY
}
