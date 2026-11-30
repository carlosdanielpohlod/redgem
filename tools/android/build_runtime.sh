#!/usr/bin/env bash
# Builds the player for Android (libredgem.so: the runtime alone, as the library a game's app
# loads) from Linux, once per kind of processor, and puts it where Build looks for it:
# runtimes/android/<abi>/ beside the Linux programs. After this,
# `redgem build <game> <out> --target android` makes .apk games.
#   tools/android/build_runtime.sh              # phones (arm64-v8a) and emulators (x86_64)
#   tools/android/build_runtime.sh x86_64       # only one
#   tools/android/build_runtime.sh --test x86_64  # the test runtime, into runtimes/android-test/<abi>/:
#                                                 # the player that plays a system test on the device
#                                                 # (tools/android/run_system_test.sh); never shipped
# REDGEM_ANDROID_CMAKE_ARGS adds arguments to the configure step, separated by spaces (none of them
# may hold one): the continuous integration compiles through ccache.
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
# (REDGEM_ENGINE_DIR: the engine's build folder's src/, when it is not build/src.)
ENGINE_DIR="${REDGEM_ENGINE_DIR:-${REPO_ROOT}/build/src}"
NDK="${REPO_ROOT}/.deps/android-ndk"
# The oldest Android the engine is built for (26 is Android 8: every 64-bit device of the last
# years). Written once, in a file the packer of the apps reads as well (see src/CMakeLists.txt).
MIN_ANDROID_API="$(tr -d '[:space:]' <"${REPO_ROOT}/tools/android/min_api.txt")"
# (REDGEM_ANDROID_JOBS: how many compilers run at once; half the processors unless said.)
JOBS="${REDGEM_ANDROID_JOBS:-$(( ($(nproc) + 1) / 2 ))}"
RUNTIMES="android"
BUILDS="build-android"
TEST_RUNTIME="OFF"
if [[ "${1:-}" == "--test" ]]; then
  RUNTIMES="android-test"
  BUILDS="build-android-test"
  TEST_RUNTIME="ON"
  shift
fi
ABIS=("$@")
for abi in ${ABIS[@]+"${ABIS[@]}"}; do
  if [[ "${abi}" == -* ]]; then
    echo "usage: build_runtime.sh [--test] [abi...]: ${abi} is not a processor (--test comes first)" >&2
    exit 2
  fi
done
read -r -a EXTRA_CMAKE_ARGS <<<"${REDGEM_ANDROID_CMAKE_ARGS:-}"
if [[ ${#ABIS[@]} -eq 0 ]]; then
  ABIS=(arm64-v8a x86_64)
fi

"${REPO_ROOT}/tools/android/fetch_toolchain.sh"
for abi in "${ABIS[@]}"; do
  build_dir="${REPO_ROOT}/${BUILDS}/${abi}"
  cmake -S "${REPO_ROOT}" -B "${build_dir}" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="${NDK}/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="${abi}" -DANDROID_PLATFORM="android-${MIN_ANDROID_API}" -DANDROID_STL=c++_static \
    -DCMAKE_BUILD_TYPE=Release -DREDGEM_BUILD_TESTS=OFF -DREDGEM_ANDROID_TEST_RUNTIME="${TEST_RUNTIME}" ${EXTRA_CMAKE_ARGS[@]+"${EXTRA_CMAKE_ARGS[@]}"}
  # (Half the processors by default: building for a phone while something else runs must not starve
  # the machine.)
  cmake --build "${build_dir}" --target redgem --parallel "${JOBS}"
  mkdir -p "${ENGINE_DIR}/runtimes/${RUNTIMES}/${abi}"
  # Without its debugging information: a tenth of the size, and it goes into every game's APK.
  "${NDK}/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip" -o "${ENGINE_DIR}/runtimes/${RUNTIMES}/${abi}/libredgem.so" \
    "${build_dir}/src/libredgem.so"
  echo "Android player ready: ${ENGINE_DIR}/runtimes/${RUNTIMES}/${abi}/libredgem.so"
done
