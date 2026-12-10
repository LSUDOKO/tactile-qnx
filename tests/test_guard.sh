#!/bin/sh
# Host test for tools/tactile-guard.c. A fake driver registers a "path"
# (a file here, a resource manager path on QNX), runs briefly and crashes
# with SIGSEGV. The guard must restart it each time and time the recovery.
set -eu
guard=${1:-build/host/tactile-guard}
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT

cat > "$dir/fake-driver.sh" <<EOF
#!/bin/sh
rm -f "$dir/stats"
sleep 0.02          # driver start-up
: > "$dir/stats"    # attached: path appears
sleep 0.05
rm -f "$dir/stats"  # QNX removes the path when the process dies
kill -SEGV \$\$
EOF
chmod +x "$dir/fake-driver.sh"

"$guard" -n 3 -w "$dir/stats" -- "$dir/fake-driver.sh" > "$dir/log"
cat "$dir/log"

test "$(grep -c 'killed by signal 11' "$dir/log")" -eq 4
test "$(grep -c 'touch back after' "$dir/log")" -eq 3
grep -q 'guard: 3 restarts, recovery mean' "$dir/log"
echo "test_guard: all checks passed"
