#!/usr/bin/env bash
# the route gate: tools/route_gate.py (docs/specs/SPEC-route-gate.md); WSL / Linux only
exec python3 "$(dirname "$0")/route_gate.py" "$@"
