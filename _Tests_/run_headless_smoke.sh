#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"

EINSTEIN_BIN="${EINSTEIN_BIN:-$ROOT_DIR/build/headless/Einstein}"
BUILD_DIR="${BUILD_DIR:-$(dirname "$EINSTEIN_BIN")}"
REX_PATH="${REX_PATH:-$ROOT_DIR/_Data_/Einstein.rex}"
SMOKE_TIMEOUT_SEC="${SMOKE_TIMEOUT_SEC:-30}"

if [ ! -x "$EINSTEIN_BIN" ]; then
	echo "ERROR: Einstein binary not found or not executable: $EINSTEIN_BIN" >&2
	exit 1
fi

if [ ! -f "$REX_PATH" ]; then
	echo "ERROR: Einstein.rex not found: $REX_PATH" >&2
	exit 1
fi

echo "==> Checking CLI flags (--help, --version, missing ROM)"
"$EINSTEIN_BIN" --help > /dev/null
"$EINSTEIN_BIN" --version > /dev/null

MISSING_DIR="$(mktemp -d)"
TMP_DIRS=("$MISSING_DIR")
cleanup() {
	for d in "${TMP_DIRS[@]}"; do
		rm -rf "$d"
	done
}
trap cleanup EXIT

if env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null "$MISSING_DIR" < /dev/null > /dev/null 2>&1; then
	echo "ERROR: Expected non-zero exit for missing ROM in $MISSING_DIR" >&2
	exit 1
fi

if [ -f "$BUILD_DIR/CTestTestfile.cmake" ]; then
	echo "==> Running ctest in $BUILD_DIR"
	ctest --test-dir "$BUILD_DIR" --output-on-failure
else
	echo "==> Skipping ctest (no CTestTestfile.cmake in $BUILD_DIR)"
fi

run_with_timeout() {
	local label="$1"
	local step="$2"
	local log_file="$3"
	local stdin_data="$4"
	shift 4

	printf "%b" "$stdin_data" | "$@" > "$log_file" 2>&1 &
	local pid=$!
	local max_ticks=$((SMOKE_TIMEOUT_SEC * 10))
	local tick=0

	while kill -0 "$pid" 2>/dev/null; do
		if [ "$tick" -ge "$max_ticks" ]; then
			echo "ERROR: [$label] $step timed out after ${SMOKE_TIMEOUT_SEC}s" >&2
			kill -TERM "$pid" 2>/dev/null || true
			sleep 0.2
			kill -KILL "$pid" 2>/dev/null || true
			wait "$pid" 2>/dev/null || true
			cat "$log_file" >&2 || true
			exit 1
		fi
		sleep 0.1
		tick=$((tick + 1))
	done

	local rc=0
	wait "$pid" || rc=$?
	if [ "$rc" -ne 0 ]; then
		echo "ERROR: [$label] $step failed with exit code $rc" >&2
		cat "$log_file" >&2 || true
		exit "$rc"
	fi
}

run_rom_smoke() {
	local rom_file="$1"
	local label="$2"
	local work_dir
	work_dir="$(mktemp -d)"
	TMP_DIRS+=("$work_dir")

	cp "$rom_file" "$work_dir/717006"
	cp "$REX_PATH" "$work_dir/Einstein.rex"

	echo "==> [$label] Boot -> save -> quit"
	run_with_timeout "$label" "Boot -> save -> quit" "$work_dir/save.log" \
		"save $work_dir/state.bin\nquit\n" \
		env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null "$work_dir"

	if [ ! -s "$work_dir/state.bin" ]; then
		echo "ERROR: [$label] state.bin was not created or is empty" >&2
		exit 1
	fi

	echo "==> [$label] Restore -> quit"
	run_with_timeout "$label" "Restore -> quit" "$work_dir/restore.log" \
		"quit\n" \
		env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null --restore="$work_dir/state.bin" "$work_dir"

	echo "==> [$label] Tap -> sleep -> screenshot -> quit"
	run_with_timeout "$label" "Tap -> sleep -> screenshot -> quit" "$work_dir/remote.log" \
		"tap 010 020\nsleep 100\nscreenshot $work_dir/screen.png\ntap 9999 0\nquit\n" \
		env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null "$work_dir"
	if ! python3 "$SCRIPT_DIR/check_png.py" "$work_dir/screen.png"; then
		echo "ERROR: [$label] the screenshot is not a valid PNG file" >&2
		cat "$work_dir/remote.log" >&2
		exit 1
	fi
	if ! grep -q "Screenshot saved" "$work_dir/remote.log" \
		|| [ "$(grep -c "The point is not on the screen" "$work_dir/remote.log")" -ne 1 ]; then
		echo "ERROR: [$label] unexpected output of the remote commands" >&2
		cat "$work_dir/remote.log" >&2
		exit 1
	fi

	echo "==> [$label] SIGTERM during sleep"
	local sleep_log="$work_dir/sleep.log"
	# keep stdin open: only the signal may end the sleep
	env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null "$work_dir" \
		< <(printf "tap 9999 0\nsleep 600000\n"; exec sleep "$SMOKE_TIMEOUT_SEC") > "$sleep_log" 2>&1 &
	local sleep_pid=$!
	sleep 2
	kill -TERM "$sleep_pid"
	local sleep_tick=0
	while kill -0 "$sleep_pid" 2>/dev/null; do
		if [ "$sleep_tick" -ge 100 ]; then
			echo "ERROR: [$label] SIGTERM did not end a sleep" >&2
			kill -KILL "$sleep_pid" 2>/dev/null || true
			cat "$sleep_log" >&2 || true
			exit 1
		fi
		sleep 0.1
		sleep_tick=$((sleep_tick + 1))
	done
	wait "$sleep_pid"

	echo "==> [$label] Faceless + SIGTERM"
	local faceless_log="$work_dir/faceless.log"
	env -u EINSTEIN_HOME "$EINSTEIN_BIN" --audio=null --screen=null --faceless "$work_dir" > "$faceless_log" 2>&1 &
	local pid=$!
	local ready=0
	for _ in $(seq 1 100); do
		if grep -q "Booting\.\.\." "$faceless_log" 2>/dev/null; then
			ready=1
			break
		fi
		if ! kill -0 "$pid" 2>/dev/null; then
			echo "ERROR: [$label] faceless process exited before readiness" >&2
			cat "$faceless_log" >&2
			exit 1
		fi
		sleep 0.05
	done
	if [ "$ready" -ne 1 ]; then
		echo "ERROR: [$label] timed out waiting for faceless readiness" >&2
		kill -KILL "$pid" 2>/dev/null || true
		cat "$faceless_log" >&2 || true
		exit 1
	fi
	kill -TERM "$pid"
	local max_ticks=$((SMOKE_TIMEOUT_SEC * 10))
	local tick=0
	while kill -0 "$pid" 2>/dev/null; do
		if [ "$tick" -ge "$max_ticks" ]; then
			echo "ERROR: [$label] faceless shutdown timed out after ${SMOKE_TIMEOUT_SEC}s" >&2
			kill -KILL "$pid" 2>/dev/null || true
			wait "$pid" 2>/dev/null || true
			cat "$faceless_log" >&2 || true
			exit 1
		fi
		sleep 0.1
		tick=$((tick + 1))
	done
	wait "$pid"
}

echo "==> Generating synthetic 8 MB ARM test ROM (EAFFFFFE at 0x0)"
SYNTH_DIR="$(mktemp -d)"
TMP_DIRS+=("$SYNTH_DIR")
python3 - "$SYNTH_DIR/717006" <<'PY'
import sys
with open(sys.argv[1], "wb") as f:
    f.write(b"\xea\xff\xff\xfe")
    f.truncate(0x800000)
PY

run_rom_smoke "$SYNTH_DIR/717006" "synthetic-rom"

if [ -n "${NEWTON_ROM_PATH:-}" ]; then
	if [ ! -f "$NEWTON_ROM_PATH" ]; then
		echo "ERROR: NEWTON_ROM_PATH does not exist: $NEWTON_ROM_PATH" >&2
		exit 1
	fi
	run_rom_smoke "$NEWTON_ROM_PATH" "real-rom"
elif [ -n "${NEWTON_ROM_URL:-}" ]; then
	DL_DIR="$(mktemp -d)"
	TMP_DIRS+=("$DL_DIR")
	echo "==> Downloading real ROM from NEWTON_ROM_URL"
	curl -fsSL "$NEWTON_ROM_URL" -o "$DL_DIR/717006.rom"
	if [ -n "${NEWTON_ROM_SHA256:-}" ]; then
		echo "$NEWTON_ROM_SHA256  $DL_DIR/717006.rom" | sha256sum -c -
	fi
	run_rom_smoke "$DL_DIR/717006.rom" "real-rom"
else
	echo "==> Skipping real-ROM check (NEWTON_ROM_PATH / NEWTON_ROM_URL not set)"
fi

echo "==> Headless smoke tests passed!"
