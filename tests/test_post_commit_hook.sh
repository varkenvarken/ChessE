#!/usr/bin/env bash
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
test_root=$(mktemp -d)
trap 'rm -rf -- "$test_root"' EXIT

repo="$test_root/repo"
mkdir -p "$repo/.githooks" "$repo/build"
cp "$repo_root/.githooks/post-commit" "$repo/.githooks/post-commit"
chmod +x "$repo/.githooks/post-commit"
git -C "$repo" init -q
git -C "$repo" config user.name "Hook Test"
git -C "$repo" config user.email "hook-test@example.invalid"
git -C "$repo" config core.hooksPath .githooks

printf 'binary-v1\n' > "$repo/build/chessd"
chmod +x "$repo/build/chessd"
git -C "$repo" add build/chessd
git -C "$repo" commit -qm "initial binary"
archives=("$repo"/history/*-chessd)
[[ ${#archives[@]} -eq 1 ]]
grep -Fxq 'binary-v1' "${archives[0]}"

printf 'unrelated\n' > "$repo/unrelated"
git -C "$repo" add unrelated
git -C "$repo" commit -qm "unrelated change"
archives=("$repo"/history/*-chessd)
[[ ${#archives[@]} -eq 1 ]]

sleep 1
printf 'binary-v2\n' > "$repo/build/chessd"
chmod +x "$repo/build/chessd"
printf 'another unrelated change\n' > "$repo/unrelated"
git -C "$repo" add unrelated
git -C "$repo" commit -qm "commit newer binary"
archives=("$repo"/history/*-chessd)
[[ ${#archives[@]} -eq 2 ]]
grep -Fxq 'binary-v2' "${archives[1]}"

printf 'post-commit hook tests passed\n'
