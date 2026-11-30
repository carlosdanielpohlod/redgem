#!/usr/bin/env bash
# Plays one of a game's system tests inside the game's own app, on the Android emulator, and exits
# as the test did (0: it passed). The app is built with the test runtime, the player that plays the
# test it is asked for instead of the game (see src/testing/device_test.hpp).
#   tools/android/run_system_test.sh <game_dir> <test.rb> [--avd <name>] [--logs <dir>] [--no-wait]
#                                    [--dry-run]
#   tools/android/run_system_test.sh games/platformer tests/system/platformer/jump_test.rb
#
# It needs:
# - the test runtime for emulators: tools/android/build_runtime.sh --test x86_64;
# - the engine's redgem, which builds the app (REDGEM; build/src/redgem unless said);
# - the Android SDK (ANDROID_HOME) with its emulator, and an emulator to start (--avd; redgem_test).
#
# The emulator is the heaviest job a machine runs. It starts only once this script holds the
# machine's heavy-job lock (the one safe builds wait on), in a scope with a memory cap
# (REDGEM_EMULATOR_MEMORY, 4G), and it is stopped by its own process ids on every way out.
# --logs keeps the emulator's output, the device's log (logcat) and, when the test took too long,
# the app's stacks in a folder. --no-wait gives up at once (exit 75) when another job holds the
# lock. --dry-run says each step without taking the lock or starting anything.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LOCK="${REDGEM_HEAVY_LOCK:-/tmp/redgem-heavy.lock}"
MEMORY="${REDGEM_EMULATOR_MEMORY:-4G}"
# How the emulator draws: with the computer's graphics card (host), or on the processor
# (swangle_indirect, swiftshader_indirect) where there is none. Games crashed SwiftShader's drawing
# so far (KNOWN_LIMITATIONS.md, Shipping).
GPU="${REDGEM_EMULATOR_GPU:-host}"
BOOT_SECONDS="${REDGEM_BOOT_SECONDS:-300}"  # an emulator that has not booted by then fails the run
TEST_SECONDS="${REDGEM_TEST_SECONDS:-600}"  # nor does a test that has not ended by then
STOP_SECONDS=30                             # how long the emulator is given to stop by itself
APP_START_SECONDS=60                        # an app not running by then has failed to start
ADB_SECONDS=120                             # an adb command that takes longer is given up
POLL_SECONDS=2
PORT=5584  # the emulator's console port (its adb name is emulator-<port>); one few others use
REDGEM="${REDGEM:-${REPO_ROOT}/build/src/redgem}"
RUNTIMES="${REDGEM_TEST_RUNTIMES:-$(dirname "${REDGEM}")/runtimes/android-test}"
SDK="${ANDROID_HOME:-${ANDROID_SDK_ROOT:-}}"
TEST_FOLDER="redgem-test"  # testing::kDeviceTestFolder
REQUEST_FILE="run.txt"     # testing::kDeviceTestRequestFile
RESULT_FILE="result.txt"   # testing::kDeviceTestResultFile
EXIT_TIMED_OUT=124
EXIT_LOCK_BUSY=75  # what safe builds exit with too: try again later

usage() {
  echo "usage: run_system_test.sh <game_dir> <test.rb> [--avd <name>] [--logs <dir>] [--no-wait]" \
    "[--dry-run]" >&2
  exit 2
}

game=""
test_file=""
avd="redgem_test"
logs=""
wait_for_lock=true
dry_run=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    --avd) [[ $# -ge 2 ]] || usage; avd="$2"; shift 2 ;;
    --logs) [[ $# -ge 2 ]] || usage; logs="$2"; shift 2 ;;
    --no-wait) wait_for_lock=false; shift ;;
    --dry-run) dry_run=true; shift ;;
    -*) usage ;;
    *)
      if [[ -z "${game}" ]]; then game="$1"; elif [[ -z "${test_file}" ]]; then test_file="$1"; else usage; fi
      shift
      ;;
  esac
done
[[ -n "${game}" && -n "${test_file}" ]] || usage
[[ "${test_file}" == *.rb ]] || { echo "the test must be a Ruby file: ${test_file}" >&2; exit 2; }

adb_tool="${SDK}/platform-tools/adb"
emulator_tool="${SDK}/emulator/emulator"
serial="emulator-${PORT}"
work_dir="$(mktemp -d)"
emulator_pid=""
logcat_pid=""
peak=""
unit="redgem-emulator-$$"  # the scope it runs in: what it used at most is read from it

say() { echo "run_system_test: $*" >&2; }

# Every program started here is started with the lock's descriptor (9) closed: one that outlives
# the script (adb's server, a stray part of the emulator) would otherwise hold the lock for ever.

# Runs a command, or says it in a dry run.
run() {
  if ${dry_run}; then
    echo "+ $*"
  else
    "$@" 9>&-
  fi
}

# (Each adb command has a time limit: one sent to an emulator that has stopped would wait for it
# for ever.)
adb_on() { run timeout "${ADB_SECONDS}" "${adb_tool}" -s "${serial}" "$@"; }

# An adb command's output, or nothing when it fails or takes too long.
adb_says() { timeout "${ADB_SECONDS}" "${adb_tool}" -s "${serial}" "$@" 2>/dev/null 9>&- | tr -d '\r' || true; }

# (These three run from the trap on the way out.)
# shellcheck disable=SC2329
# The emulator's own processes: the one started and those it started (the virtual machine).
emulator_pids() {
  [[ -n "${emulator_pid}" ]] || return 0
  echo "${emulator_pid}"
  pgrep -P "${emulator_pid}" || true
}

alive() { kill -0 "$1" 2>/dev/null; }

# Asks the emulator to stop, then stops what is left of it by its process ids, and last whatever
# is still in its own scope (what the emulator's processes started in turn).
# shellcheck disable=SC2329
stop_emulator() {
  [[ -n "${emulator_pid}" ]] || return 0
  local pids
  pids="$(emulator_pids)"
  note_peak
  say "the emulator used at most ${peak:-an unknown amount of} bytes"
  timeout 20 "${adb_tool}" -s "${serial}" emu kill >/dev/null 2>&1 9>&- || true
  local waited=0
  while alive "${emulator_pid}" && [[ ${waited} -lt ${STOP_SECONDS} ]]; do
    sleep 1
    waited=$((waited + 1))
  done
  for pid in ${pids}; do
    if alive "${pid}"; then kill -TERM "${pid}" 2>/dev/null || true; fi
  done
  sleep 2
  for pid in ${pids}; do
    if alive "${pid}"; then kill -KILL "${pid}" 2>/dev/null || true; fi
  done
  systemctl --user kill --signal=KILL "${unit}" 2>/dev/null || true
  emulator_pid=""
}

# What the emulator's scope used at most so far (it is gone once the emulator is).
note_peak() {
  local now
  now="$(systemctl --user show "${unit}" -p MemoryPeak --value 2>/dev/null || true)"
  if [[ "${now}" =~ ^[0-9]+$ ]]; then peak="${now}"; fi
}

# shellcheck disable=SC2329
stop_logcat() {
  [[ -n "${logcat_pid}" ]] || return 0
  if alive "${logcat_pid}"; then kill -TERM "${logcat_pid}" 2>/dev/null || true; fi
  logcat_pid=""
}

# shellcheck disable=SC2329
finish() {
  stop_logcat
  stop_emulator
  if [[ -n "${logs}" ]]; then
    mkdir -p "${logs}"
    cp "${work_dir}"/*.log "${work_dir}"/*.txt "${logs}/" 2>/dev/null || true
  fi
  rm -rf "${work_dir}"
}
trap finish EXIT

take_lock() {
  if ${dry_run}; then
    echo "+ flock ${LOCK}"
    return
  fi
  # (adb's server is started first, outside the lock: it outlives the script.)
  "${adb_tool}" start-server >/dev/null 2>&1 || true
  exec 9>"${LOCK}"
  if ! ${wait_for_lock}; then
    flock -n 9 || { say "another job holds ${LOCK}: try again later"; exit "${EXIT_LOCK_BUSY}"; }
    return
  fi
  say "waiting for the machine's heavy-job lock (${LOCK})"
  flock 9
}

# The emulator's bundled tcmalloc crashes it on glibc 2.39 as soon as a game draws (see
# emulator_tcmalloc_stand_in.c): an empty stand-in, loaded first under the same name, takes its
# place, and the SDK is left as it is.
tcmalloc_stand_in() {
  local stand_in="${work_dir}/libtcmalloc_minimal.so.4"
  run cc -shared -fPIC -Wl,-soname,libtcmalloc_minimal.so.4 -o "${stand_in}" \
    "${REPO_ROOT}/tools/android/emulator_tcmalloc_stand_in.c" >&2
  echo "${stand_in}"
}

start_emulator() {
  local stand_in
  stand_in="$(tcmalloc_stand_in)"
  local command=(systemd-run --user --scope --quiet "--unit=${unit}" -p "MemoryMax=${MEMORY}" -p MemorySwapMax=0
    env "LD_PRELOAD=${stand_in}" "${emulator_tool}" -avd "${avd}" -port "${PORT}" -no-window -no-audio -no-boot-anim
    -gpu "${GPU}" -no-snapshot-save)
  if ${dry_run}; then
    echo "+ ${command[*]} &"
    return
  fi
  if "${adb_tool}" devices 9>&- | grep -q "^${serial}"; then
    say "${serial} is already running: stop it first"
    exit 1
  fi
  "${command[@]}" >"${work_dir}/emulator.log" 2>&1 9>&- &
  emulator_pid=$!
  say "emulator ${avd} started (process ${emulator_pid}, at most ${MEMORY})"
}

wait_for_boot() {
  if ${dry_run}; then
    echo "+ wait for sys.boot_completed on ${serial}"
    return
  fi
  local deadline=$((SECONDS + BOOT_SECONDS))
  until [[ "$(adb_says shell getprop sys.boot_completed)" == "1" ]]; do
    if ! alive "${emulator_pid}"; then
      say "the emulator stopped while booting:"
      tail -n 20 "${work_dir}/emulator.log" >&2
      exit 1
    fi
    if [[ ${SECONDS} -ge ${deadline} ]]; then
      say "the emulator did not boot in ${BOOT_SECONDS} s"
      exit "${EXIT_TIMED_OUT}"
    fi
    sleep "${POLL_SECONDS}"
  done
  say "the emulator booted"
}

# Builds the game's app with the test runtime; prints the APK's path (the one APK in the output).
build_app() {
  local out="${work_dir}/out"
  if ${dry_run}; then
    echo "+ ${REDGEM} build ${game} ${out} --target android --android-runtimes ${RUNTIMES}" >&2
    echo "${out}/game.apk"
    return
  fi
  if ! "${REDGEM}" build "${game}" "${out}" --target android --android-runtimes "${RUNTIMES}" >&2 9>&-; then
    say "the build failed"
    return 1
  fi
  find "${out}" -maxdepth 1 -name '*.apk' | head -n 1
}

# The app's id, read from the APK by the SDK's own tool.
package_of() {
  if ${dry_run}; then
    echo "com.example.game"
    return
  fi
  local aapt2
  aapt2="$(find "${SDK}/build-tools" -name aapt2 | sort -V | tail -1)"
  "${aapt2}" dump packagename "$1"
}

# What keeps a test from ending: the emulator or the app gone, or the time up. Says it and prints
# the exit code the run ends with; prints nothing while the test may still end.
# (The app may take a moment to start: it is only missed once it ran, or after APP_START_SECONDS.)
stopper() {
  local started_at="$1" ran="$2" running="$3"
  if ! alive "${emulator_pid}"; then
    say "the emulator stopped while the test ran:"
    tail -n 20 "${work_dir}/emulator.log" >&2
    echo 1
  elif [[ -z "${running}" ]] && { ${ran} || [[ $((SECONDS - started_at)) -ge ${APP_START_SECONDS} ]]; }; then
    say "the app is not running, and it wrote no result"
    echo 1
  elif [[ $((SECONDS - started_at)) -ge ${TEST_SECONDS} ]]; then
    say "the test did not end in ${TEST_SECONDS} s: the app's stacks are in stacks.txt"
    adb_says shell debuggerd -b "${running}" >"${work_dir}/stacks.txt"
    echo "${EXIT_TIMED_OUT}"
  fi
}

# Waits for the test's result; prints its exit code.
wait_for_result() {
  local result="$1/${RESULT_FILE}" package="$2"
  if ${dry_run}; then
    echo "+ wait for ${result} while ${package} runs" >&2
    echo 0
    return
  fi
  local started_at=${SECONDS} ran=false said="" running stop
  until [[ "${said}" == exit=* ]]; do
    note_peak
    sleep "${POLL_SECONDS}"
    said="$(adb_says shell cat "${result}")"
    [[ "${said}" == exit=* ]] && break
    running="$(adb_says shell pidof "${package}")"
    [[ -n "${running}" ]] && ran=true
    stop="$(stopper "${started_at}" "${ran}" "${running}")"
    if [[ -n "${stop}" ]]; then
      echo "${stop}"
      return
    fi
  done
  echo "${said#exit=}"
}

take_lock
start_emulator
wait_for_boot
apk="$(build_app)" || exit 1
[[ -n "${apk}" ]] || { say "the build made no APK"; exit 1; }
package="$(package_of "${apk}")"
folder="/sdcard/Android/data/${package}/files/${TEST_FOLDER}"
adb_on install -r "${apk}"
adb_on shell mkdir -p "${folder}"
adb_on shell rm -f "${folder}/${RESULT_FILE}"
adb_on push "${test_file}" "${folder}/"
basename "${test_file}" >"${work_dir}/${REQUEST_FILE}"
adb_on push "${work_dir}/${REQUEST_FILE}" "${folder}/${REQUEST_FILE}"
adb_on logcat -c
# The device's log, kept as it comes (the emulator may not be there to ask once the test ends).
if ! ${dry_run}; then
  "${adb_tool}" -s "${serial}" logcat -v brief >"${work_dir}/logcat.txt" 2>&1 9>&- &
  logcat_pid=$!
fi
adb_on shell am start -n "${package}/android.app.NativeActivity"
code="$(wait_for_result "${folder}" "${package}")"
stop_logcat
if ! ${dry_run}; then
  grep -E "redgem-test|redgem.*(error|failed)|FATAL|SIGSEGV" "${work_dir}/logcat.txt" >&2 || true
fi
adb_on shell rm -f "${folder}/${REQUEST_FILE}" || true
adb_on shell am force-stop "${package}" || true
say "$(basename "${test_file}") on ${avd}: exit ${code}"
exit "${code}"
