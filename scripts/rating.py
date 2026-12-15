#!/usr/bin/env python3
import argparse
import math


def non_negative_int(value):
  try:
    number = int(value)
  except ValueError as exc:
    raise argparse.ArgumentTypeError("must be a non-negative integer") from exc
  if number < 0:
    raise argparse.ArgumentTypeError("must be a non-negative integer")
  return number


def finite_float(value):
  try:
    number = float(value)
  except ValueError as exc:
    raise argparse.ArgumentTypeError("must be a number") from exc
  if not math.isfinite(number):
    raise argparse.ArgumentTypeError("must be finite")
  return number


def positive_finite_float(value):
  number = finite_float(value)
  if number <= 0:
    raise argparse.ArgumentTypeError("must be a positive finite number")
  return number


def estimate_elo(wins, losses, draws, opponent_elo, z=1.96):
  total_games = wins + losses + draws
  if total_games == 0:
    raise ValueError("Total games must be greater than 0.")

  # Calculate observed score ratio (wins = 1, draws = 0.5, losses = 0)
  score = wins + 0.5 * draws
  w = score / total_games

  # Helper to convert a score ratio (0 to 1) into an Elo rating
  def score_to_elo(ratio):
    # Clamp ratio slightly away from 0 and 1 to avoid math domain errors
    ratio = max(1e-6, min(1 - 1e-6, ratio))
    return opponent_elo + 400 * math.log10(ratio / (1 - ratio))

  # Estimated Elo
  est_elo = score_to_elo(w)

  # Confidence interval using the Wilson score interval
  # Note: Treating half-points using sample variance (s^2) accounts for draws accurately
  mean_score = w
  variance = (
      wins * (1 - mean_score) ** 2
      + draws * (0.5 - mean_score) ** 2
      + losses * (0 - mean_score) ** 2
  ) / total_games
  std_err = math.sqrt(variance / total_games)

  # Wilson-adjusted bounds for general [0, 1] bounded scores
  z2 = z**2
  denom = 1 + z2 / total_games
  center = (w + z2 / (2 * total_games)) / denom
  # Scale standard error by sample variance relative to Bernoulli variance w*(1-w)
  var_ratio = variance / (w * (1 - w)) if 0 < w < 1 else 1.0
  half_width = (
      z
      * math.sqrt(
          (w * (1 - w) * var_ratio + z2 / (4 * total_games)) / total_games
      )
      / denom
  )

  lower_w = max(0.0, center - half_width)
  upper_w = min(1.0, center + half_width)

  lower_elo = score_to_elo(lower_w)
  upper_elo = score_to_elo(upper_w)

  return {
      "win_ratio": w,
      "estimated_elo": est_elo,
      "elo_diff": est_elo - opponent_elo,
      "ci_lower": lower_elo,
      "ci_upper": upper_elo,
  }


def main():
  parser = argparse.ArgumentParser(
      description="Estimate Elo from wins, losses, and draws against an opponent."
  )
  parser.add_argument(
      "--wins", type=non_negative_int, default=384, help="number of wins"
  )
  parser.add_argument(
      "--losses", type=non_negative_int, default=236, help="number of losses"
  )
  parser.add_argument(
      "--draws", type=non_negative_int, default=0, help="number of draws"
  )
  parser.add_argument(
      "--opponent-elo", type=finite_float, default=1550, help="opponent's Elo"
  )
  parser.add_argument("--z", type=positive_finite_float, default=1.96,
                      help="positive z-score for the confidence interval (default: 1.96)")
  args = parser.parse_args()

  if args.wins + args.losses + args.draws == 0:
    parser.error("at least one game must be supplied")

  res = estimate_elo(
      args.wins, args.losses, args.draws, args.opponent_elo, args.z
  )
  confidence_level = math.erf(args.z / math.sqrt(2)) * 100
  print(f"Score Ratio:   {res['win_ratio']:.3f}")
  print(f"Estimated Elo: {res['estimated_elo']:.1f} ({res['elo_diff']:+.1f})")
  print(
      f"{confidence_level:.0f}% CI:        "
      f"{res['ci_lower']:.1f} to {res['ci_upper']:.1f}"
  )


if __name__ == "__main__":
  main()
