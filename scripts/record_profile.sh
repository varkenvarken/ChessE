#!/usr/bin/env bash
set -euo pipefail

exec python3 "$(dirname "$0")/record_profile.py" "$@"
