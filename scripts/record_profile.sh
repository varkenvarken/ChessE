#!/usr/bin/env bash
set -euo pipefail

if (( $# != 4 )); then
    printf 'usage: %s PERF ENGINE PERF_DATA DEPTH\n' "$0" >&2
    exit 2
fi

perf_command=$1
engine=$2
perf_data=$3
depth=$4

if [[ ! "$depth" =~ ^[1-9][0-9]*$ ]]; then
    printf 'benchmark: depth must be a positive integer\n' >&2
    exit 2
fi

coproc PROFILED_ENGINE {
    "$perf_command" record -e cycles:u --all-user --user-callchains \
        -F 999 --call-graph fp -o "$perf_data" -- "$engine"
}
engine_pid=$PROFILED_ENGINE_PID
engine_in=${PROFILED_ENGINE[1]}
engine_out=${PROFILED_ENGINE[0]}

printf 'uci\nisready\nposition startpos\ngo depth %s\n' "$depth" >&"$engine_in"

found_bestmove=0
while IFS= read -r line <&"$engine_out"; do
    printf '%s\n' "$line"
    if [[ "$line" == bestmove\ * ]]; then
        printf 'quit\n' >&"$engine_in"
        found_bestmove=1
        break
    elif [[ "$line" == "info string invalid go limit" ||
            "$line" == "info string unable to start search thread" ]]; then
        printf 'benchmark: engine could not start the requested search\n' >&2
        printf 'quit\n' >&"$engine_in"
        break
    fi
done

exec {engine_in}>&-
exec {engine_out}<&-

perf_status=0
wait "$engine_pid" || perf_status=$?
if (( perf_status != 0 )); then
    exit "$perf_status"
fi
if (( ! found_bestmove )); then
    printf 'benchmark: engine exited without reporting bestmove\n' >&2
    exit 1
fi

printf 'Recorded perf data to %s\n' "$perf_data"
