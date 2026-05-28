#!/usr/bin/env bash

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
source "${SCRIPT_DIR}/lib/bench_env.sh"

DEMO_DIR="${REPO_ROOT}/benchmarks/multiply_plain/plaintext_term_demo"
RESULTS_DIR="${REPO_ROOT}/results"
if [[ -z "${SEAL_DIR:-}" ]]; then
  echo "error: set SEAL_DIR=/path/to/SEAL/build/cmake" >&2
  exit 1
fi
SEAL_VERSION_SLUG="$(bench_seal_version_slug "${SEAL_DIR}")"
BUILD_DIR="${DEMO_DIR}/build-prepared-plain-ntt-${SEAL_VERSION_SLUG}"
OUTPUT_PREFIX="${OUTPUT_PREFIX:-}"
RUN_ID="${RUN_ID:-}"
MACHINE_ID="${BENCH_MACHINE_ID:-}"

positionals=()
while [[ $# -gt 0 ]]; do
  case "$1" in
    --output-prefix)
      if [[ $# -lt 2 ]]; then
        echo "error: --output-prefix requires a value" >&2
        exit 1
      fi
      OUTPUT_PREFIX="$2"
      shift 2
      ;;
    --)
      shift
      while [[ $# -gt 0 ]]; do
        positionals+=("$1")
        shift
      done
      ;;
    -*)
      echo "error: unknown option: $1" >&2
      exit 1
      ;;
    *)
      positionals+=("$1")
      shift
      ;;
  esac
done

ITERATIONS="${positionals[0]:-500}"
TRIAL_COUNT="${positionals[1]:-7}"
OUTPUT_CSV="${positionals[2]:-}"
TIMING_LOG="${positionals[3]:-}"
DEGREE_LIST="${positionals[4]:-4096 8192}"

if [[ -z "${RUN_ID}" ]]; then
  RUN_ID="$(bench_run_id)"
fi

if [[ -z "${MACHINE_ID}" ]]; then
  MACHINE_ID="$(bench_machine_id)"
fi

DEFAULT_RUN_DIR="${RESULTS_DIR}/prepared_plain_ntt_cases/${SEAL_VERSION_SLUG}/${RUN_ID}"

if [[ -n "${OUTPUT_PREFIX}" ]]; then
  OUTPUT_CSV="${OUTPUT_PREFIX}_raw.csv"
  TIMING_LOG="${OUTPUT_PREFIX}_timing.log"
  ENV_JSON="${OUTPUT_PREFIX}_env.json"
elif [[ -z "${OUTPUT_CSV}" && -z "${TIMING_LOG}" ]]; then
  OUTPUT_CSV="${DEFAULT_RUN_DIR}/raw.csv"
  TIMING_LOG="${DEFAULT_RUN_DIR}/timing.log"
  ENV_JSON="${DEFAULT_RUN_DIR}/env.json"
elif [[ -z "${OUTPUT_CSV}" || -z "${TIMING_LOG}" ]]; then
  echo "error: positional output paths must include both OUTPUT_CSV and TIMING_LOG" >&2
  exit 1
else
  ENV_JSON="$(dirname "${OUTPUT_CSV}")/env.json"
fi

ensure_absent() {
  local path="$1"
  if [[ -e "${path}" ]]; then
    echo "error: output already exists: ${path}" >&2
    exit 1
  fi
}

ensure_absent "${OUTPUT_CSV}"
ensure_absent "${TIMING_LOG}"
ensure_absent "${ENV_JSON}"

mkdir -p "${RESULTS_DIR}"
mkdir -p "$(dirname "${OUTPUT_CSV}")"
mkdir -p "$(dirname "${TIMING_LOG}")"
mkdir -p "$(dirname "${ENV_JSON}")"

if ! command -v cmake >/dev/null 2>&1; then
  echo "error: cmake is required to build the benchmark" >&2
  exit 1
fi

mkdir -p "${BUILD_DIR}"
cmake -S "${DEMO_DIR}" -B "${BUILD_DIR}" -DSEAL_DIR="${SEAL_DIR}"
cmake --build "${BUILD_DIR}" -j

tmp_csv="$(mktemp)"
bom_csv="$(mktemp)"
header_written=0
run_started_at="$(date -Iseconds)"

{
  printf '[run]\n'
  printf 'run_started_at=%s\n' "${run_started_at}"
  printf 'run_id=%s\n' "${RUN_ID}"
  printf 'machine_id=%s\n' "${MACHINE_ID}"
  printf 'iterations=%s\n' "${ITERATIONS}"
  printf 'trial_count=%s\n' "${TRIAL_COUNT}"
  printf 'output_csv=%s\n' "${OUTPUT_CSV}"
  printf 'env_json=%s\n' "${ENV_JSON}"
  printf 'seal_dir=%s\n' "${SEAL_DIR}"
  printf 'seal_version_slug=%s\n' "${SEAL_VERSION_SLUG}"
  printf 'degree_list=%s\n' "${DEGREE_LIST}"
  printf 'modes=normal prepared_plain_ntt prepared_plain_cipher_ntt\n'
} > "${TIMING_LOG}"

for degree in ${DEGREE_LIST}; do
  degree_started_at="$(date -Iseconds)"
  degree_start_epoch="$(date +%s)"
  pattern_count=0
  quarter=$((degree / 4))

  for a_terms in 1 "${quarter}" "${degree}"; do
    for b_terms in 2 4 "${degree}"; do
      for mode_arg in "" "--prepared-plain-ntt" "--prepared-plain-cipher-ntt"; do
        pattern_count=$((pattern_count + 1))
        mode_name="normal"
        if [[ "${mode_arg}" == "--prepared-plain-ntt" ]]; then
          mode_name="prepared_plain_ntt"
        elif [[ "${mode_arg}" == "--prepared-plain-cipher-ntt" ]]; then
          mode_name="prepared_plain_cipher_ntt"
        fi
        echo "running mode=${mode_name} degree=${degree} a_terms=${a_terms} b_terms=${b_terms}" >&2

        case_csv="$("${BUILD_DIR}/plaintext_term_demo" \
          "${degree}" \
          "${a_terms}" \
          "${b_terms}" \
          "${ITERATIONS}" \
          "${TRIAL_COUNT}" \
          --csv \
          ${mode_arg})"

        if [[ "${header_written}" -eq 0 ]]; then
          printf '%s\n' "${case_csv}" >> "${tmp_csv}"
          header_written=1
        else
          printf '%s\n' "${case_csv}" | tail -n +2 >> "${tmp_csv}"
        fi
      done
    done
  done

  degree_finished_at="$(date -Iseconds)"
  degree_end_epoch="$(date +%s)"
  degree_elapsed_seconds="$((degree_end_epoch - degree_start_epoch))"
  {
    printf '\n[degree %s]\n' "${degree}"
    printf 'started_at=%s\n' "${degree_started_at}"
    printf 'finished_at=%s\n' "${degree_finished_at}"
    printf 'elapsed_seconds=%s\n' "${degree_elapsed_seconds}"
    printf 'pattern_count=%s\n' "${pattern_count}"
  } >> "${TIMING_LOG}"
done

printf '\xEF\xBB\xBF' > "${bom_csv}"
cat "${tmp_csv}" >> "${bom_csv}"
mv "${bom_csv}" "${OUTPUT_CSV}"
rm -f "${tmp_csv}"

{
  printf '\nrun_finished_at=%s\n' "$(date -Iseconds)"
} >> "${TIMING_LOG}"

bench_write_env_json \
  "${ENV_JSON}" \
  "prepared_plain_ntt_cases" \
  "${RUN_ID}" \
  "${MACHINE_ID}" \
  "${SEAL_DIR}" \
  "$(python3 -c 'import json, sys; print(json.dumps({"iterations": sys.argv[1], "trial_count": sys.argv[2], "degree_list": sys.argv[3].split(), "output_csv": sys.argv[4], "timing_log": sys.argv[5], "api_mode": "public_evaluator_api", "modes": ["normal", "prepared_plain_ntt", "prepared_plain_cipher_ntt"], "a_terms": ["1", "degree/4", "degree"], "b_terms": ["2", "4", "degree"]}, ensure_ascii=False))' "${ITERATIONS}" "${TRIAL_COUNT}" "${DEGREE_LIST}" "${OUTPUT_CSV}" "${TIMING_LOG}")"

echo "wrote ${OUTPUT_CSV}"
echo "wrote ${TIMING_LOG}"
echo "wrote ${ENV_JSON}"
