#!/usr/bin/env bash
set -euo pipefail

repo_root=$(git rev-parse --show-toplevel)
cd "$repo_root"

rounds=${ROUNDS:-500}
nodes=${NODES:-1500000}
timecontrol=${TIMECONTROL:-40/10}
seconds_per_move=${SECONDS_PER_MOVE:-}
time_control_arg="tc=$timecontrol"
time_control_value=$timecontrol
if [[ -n "$seconds_per_move" && "$seconds_per_move" != None ]]; then
    time_control_arg="st=$seconds_per_move"
    time_control_value=$time_control_arg
fi
depth=${DEPTH:-6}
cutechess_cli=${CUTECHESS_CLI:-/cutechess/build/cutechess-cli}
stockfish=${STOCKFISH:-/usr/games/stockfish}
reference_elo=${REFERENCE_ELO:-1550}
reference_engine=${REFERENCE_ENGINE:-}
mode=${1:-all}
history_dir="$repo_root/history"
opening_suite="$repo_root/tournaments/UHO_4060_v4.epd"
output_dir="$repo_root/tournaments"
csv_path="$output_dir/results.csv"
old_csv_header='timestamp,tournament_type,engine_a,engine_b,relative_elo,elo_error,nodes,depth,time_control,wins,losses,draws'
csv_header="$old_csv_header,engine_a_options,engine_b_options"

if [[ "$stockfish" != /* ]]; then
    stockfish="$repo_root/$stockfish"
fi

if [[ "$mode" != all && "$mode" != reference ]]; then
    printf 'tournament: expected mode "all" or "reference"\n' >&2
    exit 1
fi
if [[ ! "$rounds" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: ROUNDS must be a positive integer\n' >&2
    exit 1
fi
if [[ ! "$nodes" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: NODES must be a positive integer\n' >&2
    exit 1
fi
if [[ ! "$depth" =~ ^[1-9][0-9]*$ ]]; then
    printf 'tournament: DEPTH must be a positive integer\n' >&2
    exit 1
fi
if [[ ! -x "$cutechess_cli" ]]; then
    printf 'tournament: Cutechess CLI is not executable: %s\n' "$cutechess_cli" >&2
    exit 1
fi
if [[ ! -f "$opening_suite" ]]; then
    printf 'tournament: opening suite not found: %s\n' "$opening_suite" >&2
    exit 1
fi
if [[ "$mode" == reference ]]; then
    if [[ ! "$reference_elo" =~ ^[0-9]{4}$ ]] ||
        (( 10#$reference_elo < 1320 || 10#$reference_elo > 3190 )); then
        printf 'tournament: REFERENCE_ELO must be between 1320 and 3190\n' >&2
        exit 1
    fi
    if [[ ! -x "$stockfish" ]]; then
        printf 'tournament: Stockfish is not executable: %s\n' "$stockfish" >&2
        exit 1
    fi
fi

if [[ "$mode" == reference ]]; then
    if [[ -z "$reference_engine" ]]; then
        make --no-print-directory build/chessd
        reference_engine="$repo_root/build/chessd"
    elif [[ "$reference_engine" != /* ]]; then
        reference_engine="$repo_root/$reference_engine"
    fi
    if [[ ! -x "$reference_engine" || -d "$reference_engine" ]]; then
        printf 'tournament: reference engine is not executable: %s\n' "$reference_engine" >&2
        exit 1
    fi
    engine_a="$reference_engine"
    engine_a_name=$(basename "$engine_a")
    engine_b_name="stockfish-elo-$reference_elo"
    engine_b="$stockfish"
    engine_a_options=()
    engine_b_options=(option.UCI_LimitStrength=true "option.UCI_Elo=$reference_elo")
else
    mapfile -t archived_engines < <(
        find "$history_dir" -maxdepth 1 -type f -executable -name '*-chessd' -printf '%f\n' |
            LC_ALL=C sort
    )
    if (( ${#archived_engines[@]} < 2 )); then
        printf 'tournament: need at least two executable archives in %s\n' "$history_dir" >&2
        exit 1
    fi
    engine_a_name=${archived_engines[-2]}
    engine_b_name=${archived_engines[-1]}
    engine_a="$history_dir/$engine_a_name"
    engine_b="$history_dir/$engine_b_name"
    engine_a_options=(option.OwnBook=false)
    engine_b_options=(option.OwnBook=false)
fi

if [[ ${TUNING_PARAMETER+x} && ! ${TUNING_PARAMETER_0+x} ]]; then
    export TUNING_PARAMETER_0=$TUNING_PARAMETER
fi
while IFS= read -r name; do
    if [[ "$name" =~ ^TUNING_PARAMETER_([0-9]+)$ ]]; then
        index=${BASH_REMATCH[1]}
        value=$(printenv "$name")
        if [[ ! "$index" =~ ^[0-9]$ || ! "$value" =~ ^[+-]?[0-9]+$ ]]; then
            printf 'tournament: invalid %s value or index\n' "$name" >&2
            exit 1
        fi
        engine_a_options+=("arg=--p$index=$value")
    fi
done < <(compgen -e | LC_ALL=C sort)
mkdir -p "$output_dir"

if [[ ! -s "$csv_path" ]]; then
    printf '%s\n' "$csv_header" > "$csv_path"
elif [[ "$(head -n 1 "$csv_path")" == "$old_csv_header" ]]; then
    python3 - "$csv_path" "$csv_header" <<'PY'
import csv
import os
import sys
import tempfile

path, header = sys.argv[1:]
temporary = None
try:
    with open(path, newline="") as source:
        rows = list(csv.reader(source, strict=True))
    if any(len(row) != 12 for row in rows):
        raise ValueError("legacy CSV contains a row with an unexpected number of fields")
    with tempfile.NamedTemporaryFile(mode="w", newline="", dir=os.path.dirname(path),
                                     delete=False) as target:
        temporary = target.name
        writer = csv.writer(target, lineterminator="\n")
        writer.writerow(header.split(","))
        writer.writerows(row + ["", ""] for row in rows[1:])
    os.chmod(temporary, os.stat(path).st_mode)
    os.replace(temporary, path)
    temporary = None
except (OSError, csv.Error, ValueError) as error:
    print(f"tournament: cannot migrate {path}: {error}", file=sys.stderr)
    sys.exit(1)
finally:
    if temporary is not None:
        os.unlink(temporary)
PY
elif [[ "$(head -n 1 "$csv_path")" != "$csv_header" ]]; then
    printf 'tournament: CSV header in %s does not match the expected format\n' "$csv_path" >&2
    exit 1
fi

run_tournament() (
    local tournament_type=$1
    shift

    local run_timestamp
    local pgn_path
    local log_file
    local nodes_field=
    local depth_field=
    local time_control_field=

    case "$tournament_type" in
        nodes)
            nodes_field=$nodes
            ;;
        depth)
            depth_field=$depth
            ;;
        time_control|reference)
            time_control_field=$time_control_value
            ;;
        *)
            printf 'tournament: unknown tournament type: %s\n' "$tournament_type" >&2
            exit 1
            ;;
    esac

    run_timestamp=$(date '+%Y%m%d-%H:%M:%S')
    pgn_path="$output_dir/$run_timestamp-$tournament_type-$engine_a_name-vs-$engine_b_name.pgn"
    if [[ -e "$pgn_path" ]]; then
        printf 'tournament: result file already exists: %s\n' "$pgn_path" >&2
        exit 1
    fi

    # terminate if down by more than a rook and a pawn for at least 3 moves or nothing changes by more than 10 centipawns for 8 moves
    log_file=$(mktemp)
    trap 'rm -f -- "$log_file"' EXIT
    if ! "$cutechess_cli" \
        -engine "name=$engine_a_name" "cmd=$engine_a" proto=uci "${engine_a_options[@]}" \
        -engine "name=$engine_b_name" "cmd=$engine_b" proto=uci "${engine_b_options[@]}" \
        -each "$@" \
        -openings "file=$opening_suite" format=epd order=random plies=20 \
        -games 2 -rounds "$rounds" -repeat \
        -resign movecount=3 score=600 twosided=true \
        -draw movenumber=40 movecount=8 score=10 \
        -srand 2 -concurrency 12 \
        -pgnout "$pgn_path" 2>&1 | tee "$log_file"; then
        printf 'tournament: Cutechess failed; see output above\n' >&2
        exit 1
    fi

    local metrics
    metrics=$(awk -v first="$engine_a_name" -v second="$engine_b_name" '
        $1 == "Score" && $2 == "of" && $3 == first && $4 == "vs" && $5 == second ":" {
            wins = $6
            losses = $8
            draws = $10
            found_score = 1
        }
        $1 == "Elo" && $2 == "difference:" {
            relative_elo = $3
            elo_error = $5
            sub(/,$/, "", elo_error)
            found_elo = 1
        }
        END {
            if (!found_score || !found_elo) exit 1
            print relative_elo, elo_error, wins, losses, draws
        }
    ' "$log_file") || {
        printf 'tournament: could not find final results in Cutechess output\n' >&2
        exit 1
    }
    local relative_elo elo_error wins losses draws
    read -r relative_elo elo_error wins losses draws <<< "$metrics"

    if [[ ! "$wins" =~ ^[0-9]+$ || ! "$losses" =~ ^[0-9]+$ || ! "$draws" =~ ^[0-9]+$ ]] ||
        (( wins + losses + draws != rounds * 2 )); then
        printf 'tournament: incomplete match (%s-%s-%s; expected %s games); PGN retained: %s\n' \
            "$wins" "$losses" "$draws" "$((rounds * 2))" "$pgn_path" >&2
        exit 1
    fi

    local options_a options_b name_a name_b
    options_a=$(IFS=' '; printf '%s' "${engine_a_options[*]}")
    options_b=$(IFS=' '; printf '%s' "${engine_b_options[*]}")
    options_a=${options_a//\"/\"\"}
    options_b=${options_b//\"/\"\"}
    name_a=${engine_a_name//\"/\"\"}
    name_b=${engine_b_name//\"/\"\"}
    printf '"%s","%s","%s","%s",%s,%s,%s,%s,"%s",%s,%s,%s,"%s","%s"\n' \
        "$run_timestamp" "$tournament_type" "$name_a" "$name_b" \
        "$relative_elo" "$elo_error" "$nodes_field" "$depth_field" \
        "$time_control_field" "$wins" "$losses" "$draws" "$options_a" "$options_b" >> "$csv_path"
    printf 'Saved %s PGN: %s\n' "$tournament_type" "$pgn_path"
)

if [[ "$mode" == reference ]]; then
    run_tournament reference "$time_control_arg"
else
    run_tournament nodes tc=inf "nodes=$nodes"
    run_tournament depth tc=inf "depth=$depth"
    run_tournament time_control "$time_control_arg"
fi
