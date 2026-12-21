#!/usr/bin/env python3
import argparse
import csv
import re
import sys
from collections import defaultdict
from pathlib import Path
from statistics import mean

import chess.pgn


CSV_HEADER = [
    "name",
    "games",
    "wins",
    "losses",
    "draws",
    "unfinished",
    "adjudication",
    "mate",
    "pat",
    "time",
    "other",
    "ply min",
    "ply max",
    "ply mean",
    "duration count",
    "duration min seconds",
    "duration max seconds",
    "duration mean seconds",
]


class GameBuilder(chess.pgn.GameBuilder):
    def handle_error(self, error):
        self.game.errors.append(error)


def duration_seconds(value):
    match = re.fullmatch(r"(\d+):([0-5]\d):([0-5]\d(?:\.\d+)?)", value)
    if not match:
        raise ValueError(f"invalid GameDuration: {value!r}")
    hours, minutes, seconds = match.groups()
    return int(hours) * 3600 + int(minutes) * 60 + float(seconds)


def termination(game, final_node):
    header = game.headers.get("Termination", "").strip().lower()
    description = " ".join([header, *final_node.comments]).lower()
    if "adjudicat" in description:
        return "adjudication"
    if header == "time" or any(
        term in description
        for term in ("time forfeit", "time control", "on time", "timeout", "flag fall")
    ):
        return "time"
    if "checkmate" in description or header == "mate":
        return "mate"
    if "stalemate" in description or header == "pat":
        return "pat"
    board = final_node.board()
    if board.is_checkmate():
        return "mate"
    if board.is_stalemate():
        return "pat"
    return "other"


def analyze(path):
    players = defaultdict(
        lambda: {
            "games": 0,
            "wins": 0,
            "losses": 0,
            "draws": 0,
            "unfinished": 0,
            "adjudication": 0,
            "mate": 0,
            "pat": 0,
            "time": 0,
            "other": 0,
            "plies": [],
            "durations": [],
        }
    )
    with path.open(encoding="utf-8-sig") as file:
        game_number = 0
        while (game := chess.pgn.read_game(file, Visitor=GameBuilder)) is not None:
            game_number += 1
            if game.errors:
                raise ValueError(f"game {game_number}: {game.errors[0]}")
            result = game.headers.get("Result", "*")
            outcomes = {
                "1-0": ("wins", "losses"),
                "0-1": ("losses", "wins"),
                "1/2-1/2": ("draws", "draws"),
                "*": ("unfinished", "unfinished"),
            }
            if result not in outcomes:
                raise ValueError(f"game {game_number}: invalid Result: {result!r}")
            try:
                duration = (
                    duration_seconds(game.headers["GameDuration"])
                    if "GameDuration" in game.headers
                    else None
                )
                final_node = game.end()
                ending = termination(game, final_node)
            except ValueError as error:
                raise ValueError(f"game {game_number}: {error}") from error
            plies = sum(1 for _ in game.mainline_moves())
            for name, outcome in zip(
                (game.headers["White"], game.headers["Black"]), outcomes[result]
            ):
                player = players[name]
                player["games"] += 1
                player[outcome] += 1
                player[ending] += 1
                player["plies"].append(plies)
                if duration is not None:
                    player["durations"].append(duration)
    return players


def write_csv(players, output):
    writer = csv.writer(output, lineterminator="\n")
    writer.writerow(CSV_HEADER)
    for name, player in sorted(players.items()):
        plies = player["plies"]
        durations = player["durations"]
        writer.writerow(
            [
                name,
                *(player[key] for key in CSV_HEADER[1:11]),
                min(plies),
                max(plies),
                f"{mean(plies):.2f}",
                len(durations),
                *(
                    [
                        f"{value:.2f}"
                        for value in (min(durations), max(durations), mean(durations))
                    ]
                    if durations
                    else ("", "", "")
                ),
            ]
        )


def main():
    parser = argparse.ArgumentParser(description="Summarize a PGN tournament as CSV.")
    parser.add_argument("pgn", type=Path, help="PGN file to analyze")
    args = parser.parse_args()
    try:
        players = analyze(args.pgn)
    except (OSError, UnicodeError, ValueError) as error:
        parser.exit(1, f"{parser.prog}: {error}\n")
    write_csv(players, sys.stdout)


if __name__ == "__main__":
    main()
