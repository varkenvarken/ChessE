#!/usr/bin/env bash
set -euo pipefail

repo_root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
test_root=$(mktemp -d)
trap 'rm -rf -- "$test_root"' EXIT

mkdir -p "$test_root/build/coverage/src/engine" "$test_root/build/coverage/tests"
cp "$repo_root/Makefile" "$test_root/Makefile"
printf 'stale\n' > "$test_root/build/coverage/src/engine/bitmap.gcda"
printf 'stale\n' > "$test_root/build/coverage/tests/test_engine.gcda"
printf 'keep\n' > "$test_root/unrelated.gcda"

cat > "$test_root/mock-make" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
for file in build/coverage/src/engine/bitmap.gcda build/coverage/tests/test_engine.gcda; do
    if [[ -e "$file" ]]; then
        printf 'stale coverage data survived: %s\n' "$file" >&2
        exit 1
    fi
done
EOF
cat > "$test_root/build/test_engine_coverage" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
printf 'new\n' > build/coverage/src/engine/bitmap.gcda
printf 'new\n' > build/coverage/tests/test_engine.gcda
EOF
cat > "$test_root/build/test_uci_protocol_coverage" <<'EOF'
#!/usr/bin/env bash
exit 0
EOF
cp "$test_root/build/test_uci_protocol_coverage" "$test_root/build/test_perft_command_coverage"
cat > "$test_root/build/chessd_coverage" <<'EOF'
#!/usr/bin/env bash
echo 'bestmove e2e4'
EOF
cat > "$test_root/mock-gcovr" <<'EOF'
#!/usr/bin/env bash
set -euo pipefail
test "$(cat build/coverage/src/engine/bitmap.gcda)" = new
test "$(cat build/coverage/tests/test_engine.gcda)" = new
test "$(cat unrelated.gcda)" = keep
EOF
chmod +x "$test_root/mock-make" "$test_root/mock-gcovr" \
    "$test_root/build/test_engine_coverage" "$test_root/build/test_uci_protocol_coverage" \
    "$test_root/build/test_perft_command_coverage" "$test_root/build/chessd_coverage"

for run in 1 2; do
    make -s -C "$test_root" coverage MAKE="$test_root/mock-make" GCOVR="$test_root/mock-gcovr"
done
printf 'coverage reset tests passed\n'
