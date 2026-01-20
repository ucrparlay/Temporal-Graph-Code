#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "${SCRIPT_DIR}/graphs.sh"

KCORE_DIR="${SCRIPT_DIR}/../kcore/KCore"
KCORE_BIN="${KCORE_DIR}/kcore"
KCORE_OTF_BIN="${KCORE_DIR}/kcore_otf"
CSV_FILE="${CSV_FILE:-${SCRIPT_DIR}/kcore_results.csv}"

if [[ ! -x "${KCORE_BIN}" || ! -x "${KCORE_OTF_BIN}" ]]; then
  echo "Error: missing binaries: ${KCORE_BIN} or ${KCORE_OTF_BIN}" >&2
  exit 1
fi

if [[ ! -f "${CSV_FILE}" || ! -s "${CSV_FILE}" ]]; then
  echo "graph,start,end,variant,exit_code,avg_time" > "${CSV_FILE}"
fi

csv_escape() {
  local value="$1"
  value="${value//\"/\"\"}"
  value="${value//$'\n'/\\n}"
  printf '"%s"' "${value}"
}

run_and_record() {
  local graph_name="$1"
  local start_time="$2"
  local end_time="$3"
  local variant="$4"
  shift 4
  local output_file output status avg_time
  output_file="$(mktemp)"
  set +e
  "$@" >"${output_file}" 2>&1
  status=$?
  set -e
  output="$(cat "${output_file}")"
  avg_time="$(awk -F': ' '/Average time:/{print $2; exit}' "${output_file}")"
  rm -f "${output_file}"
  printf '%s,%s,%s,%s,%s,%s\n' \
    "$(csv_escape "${graph_name}")" \
    "$(csv_escape "${start_time}")" \
    "$(csv_escape "${end_time}")" \
    "$(csv_escape "${variant}")" \
    "${status}" \
    "$(csv_escape "${avg_time}")" >> "${CSV_FILE}"
  if [[ "${status}" -ne 0 ]]; then
    echo "${output}" >&2
    return "${status}"
  fi
}

run_one() {
  local graph_name="$1"
  local start_time="$2"
  local end_time="$3"
  local path="${BIN_DIR}/${graph_name}.bin"
  echo "Graph: ${graph_name} (bin), window: [${start_time}, ${end_time}]"
  run_and_record "${graph_name}" "${start_time}" "${end_time}" "kcore" \
    "${KCORE_BIN}" -b -i "${path}" -s "${start_time}" -e "${end_time}"
  run_and_record "${graph_name}" "${start_time}" "${end_time}" "kcore_otf" \
    "${KCORE_OTF_BIN}" -b -i "${path}" -s "${start_time}" -e "${end_time}"
}

for graph in "${GRAPHS[@]}"; do
  run_one "${graph}" 0 10000
  run_one "${graph}" 0 5000
done
