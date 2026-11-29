#!/usr/bin/env bash
# Plays one of a game's system tests inside the game's own app, on the Android emulator, and exits
# as the test did (0: it passed). The app is built with the test runtime, the player that plays the
# test it is asked for instead of the game (see src/testing/device_test.hpp).
#   tools/android/run_system_test.sh <game_dir> <test.rb> [--avd <name>] [--logs <dir>] [--dry-run]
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
# --logs keeps the emulator's output and the device's log (logcat) in a folder. --dry-run says each
# step without taking the lock or starting anything.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
LOCK="${REDGEM_HEAVY_LOCK:-/tmp/redgem-heavy.lock}"
MEMORY="${REDGEM_EMULATOR_MEMORY:-4G}"
BOOT_SECONDS="${REDGEM_BOOT_SECONDS:-300}"  # an emulator that has not booted by then fails the run
TEST_SECONDS="${REDGEM_TEST_SECONDS:-600}"  # nor does a test that has not ended by then
STOP_SECONDS=30                             # how long the emulator is given to stop by itself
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

usage() {
  echo "usage: run_system_test.sh <game_dir> <test.rb> [--avd <name>] [--logs <dir>] [--dry-run]" >&2
  exit 2
}

game=""
test_file=""
avd="redgem_test"
logs=""
dry_run=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    --avd) [[ $# -ge 2 ]] || usage; avd="$2"; shift 2 ;;
    --logs) [[ $# -ge 2 ]] || usage; logs="$2"; shift 2 ;;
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

# Runs a command, or says it in a dry run.
run() {
  if ${dry_run}; then
    echo "+ $*"
  else
    "$@"
  fi
}

# (Each adb command has a time limit: one sent to an emulator that has stopped would wait for it
# for ever.)
adb_on() { run timeout "${ADB_SECONDS}" "${adb_tool}" -s "${serial}" "$@"; }

# (These three run from the trap on the way out.)
# shellcheck disable=SC2329
# The emulator's own processes: the one started and those it started (the virtual machine).
emulator_pids() {
  [[ -n "${emulator_pid}" ]] || return 0
  echo "${emulator_pid}"
  pgrep -P "${emulator_pid}" || true
}

alive() { kill -0 "$1" 2>/dev/null; }

# Asks the emulator to stop, then stops what is left of it by its process ids.
# shellcheck disable=SC2329
stop_emulator() {
  [[ -n "${emulator_pid}" ]] || return 0
  local pids
  pids="$(emulator_pids)"
  note_peak
  say "the emulator used at most ${peak:-an unknown amount of} bytes"
  timeout 20 "${adb_tool}" -s "${serial}" emu kill >/dev/null 2>&1 || true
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
  exec 9>"${LOCK}"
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
    -gpu swiftshader_indirect -no-snapshot-save)
  if ${dry_run}; then
    echo "+ ${command[*]} &"
    return
  fi
  if "${adb_tool}" devices | grep -q "^${serial}"; then
    say "${serial} is already running: stop it first"
    exit 1
  fi
  "${command[@]}" >"${work_dir}/emulator.log" 2>&1 &
  emulator_pid=$!
  say "emulator ${avd} started (process ${emulator_pid}, at most ${MEMORY})"
}

wait_for_boot() {
  if ${dry_run}; then
    echo "+ wait for sys.boot_completed on ${serial}"
    return
  fi
  local deadline=$((SECONDS + BOOT_SECONDS))
  until [[ "$(timeout "${ADB_SECONDS}" "${adb_tool}" -s "${serial}" shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" == "1" ]]; do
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

# Builds the game's app with the test runtime; prints the APK's path.
build_app() {
  if ${dry_run}; then
    echo "+ ${REDGEM} build ${game} ${work_dir}/out --target android --android-runtimes ${RUNTIMES}" >&2
    echo "${work_dir}/out/game.apk"
    return
  fi
  "${REDGEM}" build "${game}" "${work_dir}/out" --target android --android-runtimes "${RUNTIMES}" |
    sed -n 's/.*adb install //p'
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

# Waits for the test's result; prints its exit code.
wait_for_result() {
  local result="$1/${RESULT_FILE}"
  if ${dry_run}; then
    echo "+ wait for ${result}" >&2
    echo 0
    return
  fi
  local deadline=$((SECONDS + TEST_SECONDS))
  local said=""
  until [[ "${said}" == exit=* ]]; do
    note_peak
    if ! alive "${emulator_pid}"; then
      say "the emulator stopped while the test ran:"
      tail -n 20 "${work_dir}/emulator.log" >&2
      echo 1
      return
    fi
    if [[ ${SECONDS} -ge ${deadline} ]]; then
      say "the test did not end in ${TEST_SECONDS} s"
      echo "${EXIT_TIMED_OUT}"
      return
    fi
    sleep "${POLL_SECONDS}"
    said="$(timeout "${ADB_SECONDS}" "${adb_tool}" -s "${serial}" shell cat "${result}" 2>/dev/null | tr -d '\r' || true)"
  done
  echo "${said#exit=}"
}

take_lock
start_emulator
wait_for_boot
apk="$(build_app)"
[[ -n "${apk}" ]] || { say "the build failed"; exit 1; }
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
  "${adb_tool}" -s "${serial}" logcat -v brief >"${work_dir}/logcat.txt" 2>&1 &
  logcat_pid=$!
fi
adb_on shell am start -n "${package}/android.app.NativeActivity"
code="$(wait_for_result "${folder}")"
stop_logcat
if ! ${dry_run}; then
  grep -E "redgem-test|redgem.*(error|failed)|FATAL|SIGSEGV" "${work_dir}/logcat.txt" >&2 || true
fi
adb_on shell rm -f "${folder}/${REQUEST_FILE}" || true
adb_on shell am force-stop "${package}" || true
say "$(basename "${test_file}") on ${avd}: exit ${code}"
exit "${code}"
