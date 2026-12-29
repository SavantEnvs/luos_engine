#!/usr/bin/env bash
#
# mayhem/build.sh — builds the Luos engine + Robus network for the host (STUB HAL), then the fuzz
# harnesses (sanitized) and the functional selftest (normal flags). Offline: no dependency is fetched.
# The upstream build is PlatformIO (no Makefile/CMake), so the sources are compiled directly, the same
# file set as source_filter_script.py + robus_network's library.json.
set -euo pipefail

[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

INCS=(-I engine -I engine/OD -I engine/core/inc -I engine/IO/inc
      -I engine/profiles/state -I engine/profiles/motor -I engine/profiles/servo_motor -I engine/profiles/voltage
      -I engine/bootloader -I engine/HAL/STUB
      -I network/ws_network/inc -I network/ws_network -I network/ws_network/HAL/NATIVE -I network/serial_network/inc -I network/serial_network -I network/serial_network/HAL/NATIVE -I network/robus_network/inc -I network/robus_network -I network/robus_network/HAL/STUB
      -I tool_services/gate -I tool_services/gate/TinyJSON -I tool_services/pipe -I tool_services/pipe/SERIAL
      -I mayhem)
# LOCAL_PHY_NB=2: Robus plus the serial or the ws phy (upstream sizes it by build flag, engine_config.h).
# node_config.h is injected like the upstream platformio.ini does (-include); UNIT_TEST selects the
# mockable Luos_assert (defined in mayhem/luos_ctx.c as abort()).
DEFS=(-DUNIT_TEST -DLOCAL_PHY_NB=2 -DLUOSHAL=STUB -include mayhem/node_config.h -std=gnu11)

SRCS=(engine/core/src/*.c engine/IO/src/*.c engine/profiles/*/*.c engine/bootloader/*.c
      engine/HAL/STUB/luos_hal.c
      network/serial_network/src/*.c network/ws_network/src/*.c network/robus_network/src/*.c network/robus_network/HAL/STUB/robus_hal.c
      tool_services/gate/*.c tool_services/gate/TinyJSON/*.c
      mayhem/luos_ctx.c)

# build_lib <outdir> <flags...>: compile every library source into <outdir>/luos.a
build_lib() {
  local out="$1"; shift
  mkdir -p "$out"
  local objs=() src o
  for src in "${SRCS[@]}"; do
    o="$out/$(echo "${src%.c}" | tr / _).o"
    objs+=("$o")
    "$CC" "$@" "${DEFS[@]}" "${INCS[@]}" -c "$src" -o "$o" &
    while [ "$(jobs -r | wc -l)" -ge "$MAYHEM_JOBS" ]; do wait -n; done
  done
  wait
  rm -f "$out/luos.a"
  ar rcs "$out/luos.a" "${objs[@]}"
}

# 1) Functional selftest: project's NORMAL flags, separate build dir.
build_lib mayhem/build-tests -O1 -g $COVERAGE_FLAGS
"$CC" -O1 -g $COVERAGE_FLAGS "${DEFS[@]}" "${INCS[@]}" mayhem/selftest.c mayhem/build-tests/luos.a -o /mayhem/luos_selftest

# 1b) Upstream's own Unity suite (platformio.ini env native: -DUNIT_TEST -DLUOSHAL=STUB, upstream's
# test/_resources/node_config.h, engine + robus_network only, no LOCAL_PHY_NB override). Unity itself is a
# PlatformIO lib_dep; the Dockerfile pre-fetches it (pinned, checksum-verified) into /opt/toolchains/deps.
# unit_test.h includes "../../../.pio/libdeps/native/Unity/src/unity.h": a shim tree makes that resolve.
UNITY_SRC="${UNITY_SRC:-/opt/toolchains/deps/unity-2.6.0/src}"
UT=mayhem/build-unity
rm -rf "$UT"; mkdir -p "$UT/.pio/libdeps/native" "$UT/shim/a/b"
ln -s "$(dirname "$UNITY_SRC")" "$UT/.pio/libdeps/native/Unity"
SAVE_DEFS=("${DEFS[@]}"); SAVE_SRCS=("${SRCS[@]}")
DEFS=(-DUNIT_TEST -DLUOSHAL=STUB -include test/_resources/node_config.h -std=gnu11)
SRCS=(engine/core/src/*.c engine/IO/src/*.c engine/profiles/*/*.c engine/bootloader/*.c engine/HAL/STUB/luos_hal.c
      network/robus_network/src/*.c network/robus_network/HAL/STUB/robus_hal.c)
UT_INCS=("${INCS[@]}" -I test/_resources/Unity -I test/_resources/Scenarios -I "$UT/shim/a/b" -I "$UNITY_SRC" -I engine/core/src -I engine/IO/src -I engine/profiles/state -I engine/profiles/motor -I engine/profiles/servo_motor -I engine/profiles/voltage -I network/robus_network/src)
build_lib "$UT/lib" -O0 -g $COVERAGE_FLAGS
: > "$UT/tests.list"
for t in $(find test/tests_core -name main.c | sort); do
  name="$(dirname "$t" | sed 's|test/tests_core/||; s|/|_|g')"
  if "$CC" -O0 -g $COVERAGE_FLAGS "${DEFS[@]}" "${UT_INCS[@]}" "$t" test/_resources/Unity/unit_test.c \
       test/_resources/Scenarios/default_scenario.c "$UNITY_SRC/unity.c" "$UT/lib/luos.a" -lm -o "/mayhem/unity_$name"; then
    echo "unity_$name" >> "$UT/tests.list"
  else
    echo "unity test $name failed to build" >&2; exit 1
  fi
done
DEFS=("${SAVE_DEFS[@]}"); SRCS=("${SAVE_SRCS[@]}")

# 2) Sanitized project + harnesses.
build_lib mayhem/build-fuzz -O1 $SANITIZER_FLAGS $DEBUG_FLAGS -fsanitize=fuzzer-no-link
"$CXX" $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o mayhem/build-fuzz/lsan_off.o
"$CC" $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o mayhem/build-fuzz/standalone_main.o

for h in mayhem/harnesses/fuzz_*.c; do
  name="$(basename "${h%.c}")"
  "$CC" -O1 $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" "${INCS[@]}" $LIB_FUZZING_ENGINE "$h" \
        mayhem/build-fuzz/luos.a mayhem/build-fuzz/lsan_off.o -lm -o "/mayhem/$name"
  "$CC" -O1 $SANITIZER_FLAGS $DEBUG_FLAGS "${DEFS[@]}" "${INCS[@]}" "$h" mayhem/build-fuzz/standalone_main.o \
        mayhem/build-fuzz/luos.a mayhem/build-fuzz/lsan_off.o -lm -o "/mayhem/$name-standalone"
done
