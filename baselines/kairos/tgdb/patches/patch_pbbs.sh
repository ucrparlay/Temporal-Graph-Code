#!/usr/bin/env bash
set -euo pipefail

PBBS_DIR="$1"

HEADER="$PBBS_DIR/common/sampleSort.h"

if ! grep -q '^#pragma once' "$HEADER"; then
    sed -i '1i#pragma once' "$HEADER"
fi

sed -i 's/\bsequence::scan/::sequence::scan/g' "$HEADER"

# ------------------------------------------------------------------
# Install compatibility ndHash.h
# ------------------------------------------------------------------
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"

cp -f \
    "$SCRIPT_DIR/ndHash.h" \
    "$PBBS_DIR/common/ndHash.h"