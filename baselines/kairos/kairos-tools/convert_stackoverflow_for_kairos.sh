#!/usr/bin/env bash
set -euo pipefail

SNAP=${1:-sx-stackoverflow.txt.snap}
CONVERTER=${2:-./wghTemporalSNAPtoAdj}

if [[ ! -f "$SNAP" ]]; then
  echo "Missing input: $SNAP" >&2
  exit 1
fi
if [[ ! -x "$CONVERTER" ]]; then
  echo "Missing executable converter: $CONVERTER" >&2
  exit 1
fi

# Directed output is useful for path algorithms; BFS/CC/K-core need symmetric.
"$CONVERTER" "$SNAP" "$SNAP.ligra"
"$CONVERTER" -s "$SNAP" "$SNAP.ligra.symmetric"

echo "Generated:"
ls -lh "$SNAP.ligra" "$SNAP.ligra.symmetric"