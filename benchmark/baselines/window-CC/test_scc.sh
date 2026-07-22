#!/usr/bin/env bash
set -Eeuo pipefail

# ============================================================
# User configuration
# Add/remove dataset base names here. Do not include .bin.
# ============================================================
DATASETS=(
  "bluesky"
#  "soc-youtube-growth"
#  "ethereum"
#  "soc-bitcoin"
#  "btc_stream_unweighted"
)

# Paths may also be overridden through environment variables.
DATA_DIR="${DATA_DIR:-/data3/phwang/dataset}"
RAW_DIR="${RAW_DIR:-${DATA_DIR}/graphtide_raw}"
LOG_DIR="${LOG_DIR:-${DATA_DIR}/logs}"

BIN2TIMESTAMP="${BIN2TIMESTAMP:-./bin2timestamp}"
CONVERT_TO_MONTH="${CONVERT_TO_MONTH:-./convert_to_month}"
CONVERT_TO_BIN_DIRECT="${CONVERT_TO_BIN_DIRECT:-./convert_to_bin_direct}"
RUN_SCC="${RUN_SCC:-./run_scc}"

HF_REPO="${HF_REPO:-DynamicGraphsProvider/GraphTide}"

# Pipeline controls. Set FORCE=1 to rebuild existing outputs.
FORCE="${FORCE:-0}"
DO_RUN_SCC="${DO_RUN_SCC:-1}"

# Large text intermediates consume substantial disk space.
# Defaults keep the downloaded GraphTide binary but remove text intermediates
# after the final .bin/.query files are built successfully.
KEEP_RAW="${KEEP_RAW:-1}"
KEEP_TXT="${KEEP_TXT:-0}"
KEEP_MONTH_TXT="${KEEP_MONTH_TXT:-0}"

mkdir -p "${DATA_DIR}" "${RAW_DIR}" "${LOG_DIR}"

log() {
  printf '[%(%F %T)T] %s\n' -1 "$*"
}

die() {
  echo "Error: $*" >&2
  exit 1
}

require_executable() {
  local path="$1"
  [[ -x "${path}" ]] || die "required executable is missing or not executable: ${path}"
}

hf_download_one() {
  local repo_path="$1"

  if command -v hf >/dev/null 2>&1; then
    hf download "${HF_REPO}" "${repo_path}" \
      --repo-type dataset \
      --local-dir "${RAW_DIR}"
  elif command -v huggingface-cli >/dev/null 2>&1; then
    huggingface-cli download "${HF_REPO}" "${repo_path}" \
      --repo-type dataset \
      --local-dir "${RAW_DIR}"
  else
    die "neither 'hf' nor 'huggingface-cli' was found. Install with: python3 -m pip install -U huggingface_hub hf_xet"
  fi
}

require_executable "${BIN2TIMESTAMP}"
require_executable "${CONVERT_TO_MONTH}"
require_executable "${CONVERT_TO_BIN_DIRECT}"
if [[ "${DO_RUN_SCC}" == "1" ]]; then
  require_executable "${RUN_SCC}"
fi

for graph in "${DATASETS[@]}"; do
  log "========== ${graph} =========="

  repo_path="signal_graphs/${graph}.bin"
  raw_bin="${RAW_DIR}/${repo_path}"
  txt_file="${DATA_DIR}/${graph}.txt"
  month_file="${DATA_DIR}/${graph}"
  final_bin="${DATA_DIR}/${graph}.bin"
  query_file="${DATA_DIR}/${graph}.query"
  run_log="${LOG_DIR}/${graph}.scc.log"

  # If the final files already exist, skip all expensive preprocessing.
  if [[ "${FORCE}" != "1" && -s "${final_bin}" && -s "${query_file}" ]]; then
    log "Final binary/query already exist; skipping download and conversion"
  else
    # 1. Download the original GraphTide binary.
    if [[ "${FORCE}" == "1" || ! -s "${raw_bin}" ]]; then
      log "Downloading ${repo_path}"
      hf_download_one "${repo_path}"
    else
      log "Raw binary already exists: ${raw_bin}"
    fi
    [[ -s "${raw_bin}" ]] || die "download did not produce ${raw_bin}"

    # 2. GraphTide .bin -> plain text: u v timestamp
    if [[ "${FORCE}" == "1" || ! -s "${txt_file}" ]]; then
      log "Converting GraphTide binary to text"
      rm -f "${txt_file}.tmp"
      "${BIN2TIMESTAMP}" "${raw_bin}" "${txt_file}.tmp"
      mv -f "${txt_file}.tmp" "${txt_file}"
    else
      log "Timestamp text already exists: ${txt_file}"
    fi

    # 3. Aggregate/discretize timestamps by month.
    #    Input : DATA_DIR/name.txt
    #    Output: DATA_DIR/name   (no extension), matching your existing workflow.
    if [[ "${FORCE}" == "1" || ! -s "${month_file}" ]]; then
      log "Converting timestamps to month-level values"
      rm -f "${month_file}.tmp"
      "${CONVERT_TO_MONTH}" "${txt_file}" "${month_file}.tmp"
      mv -f "${month_file}.tmp" "${month_file}"
    else
      log "Month-level text already exists: ${month_file}"
    fi

    # 4. Month-level text -> your directed temporal binary + query file.
    log "Building directed temporal binary and query file"
    rm -f "${final_bin}.tmp" "${query_file}.tmp"
    "${CONVERT_TO_BIN_DIRECT}" \
      "${month_file}" \
      "${final_bin}.tmp" \
      "${query_file}.tmp"
    mv -f "${final_bin}.tmp" "${final_bin}"
    mv -f "${query_file}.tmp" "${query_file}"
  fi

  # 5. Run temporal SCC.
  if [[ "${DO_RUN_SCC}" == "1" ]]; then
    log "Running temporal SCC; log: ${run_log}"
    "${RUN_SCC}" \
      --graph_type=timestamp \
      --graph_name="${graph}" \
      --input="${final_bin}" \
      --format=bin \
      --query_file="${query_file}" \
      --rounds=1 \
      --warmup_rounds=0 \
      --bidirectional=false \
      --modes=temporal \
      2>&1 | tee "${run_log}"
  fi

  # Cleanup only after the final binary and query file both exist.
  if [[ -s "${final_bin}" && -s "${query_file}" ]]; then
    [[ "${KEEP_TXT}" == "1" ]] || rm -f "${txt_file}"
    [[ "${KEEP_MONTH_TXT}" == "1" ]] || rm -f "${month_file}"
    [[ "${KEEP_RAW}" == "1" ]] || rm -f "${raw_bin}"
  fi

  log "Completed ${graph}"
done

log "All datasets completed"