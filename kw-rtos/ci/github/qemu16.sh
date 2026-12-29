#!/bin/sh
# Run from kw-rtos. Use verify after the full qemu_m3_c16 build, in CI or locally.
# kw-rtos에서 실행한다. CI와 로컬 모두 qemu_m3_c16 전체 빌드 후 verify를 사용한다.
set -eu

case ${1:-} in
prepare)
    sudo apt-get update
    sudo apt-get install -y --no-install-recommends git build-essential cmake ninja-build pkg-config patch \
        python3-dev python3-venv python3-pip flex bison libglib2.0-dev libpixman-1-dev libfdt-dev
    mkdir -p build
    {
        cat /etc/os-release
        uname -m
        cc --version
        python3 -VV
        dpkg-query -W libc6 libglib2.0-dev libpixman-1-dev libfdt-dev
    } >build/qemu-host.txt
    exit 0 ;;
verify)
    ;;
*)
    echo "usage: $0 prepare|verify" >&2
    exit 2 ;;
esac

board=build/qemu_m3_c16
baseline=doc/SIZES.md
if [ -n "${BASE_COMMIT:-}" ] && git show "$BASE_COMMIT:kw-rtos/doc/SIZES.md" >build/base-sizes.md; then
    baseline=build/base-sizes.md
fi
python3 -B scripts/kwsize.py headroom --md "$baseline" "$board"/images/*/size.json >build/headroom.md
cat build/headroom.md
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    cat build/headroom.md >>"$GITHUB_STEP_SUMMARY"
fi

for test in ci_file kwqemu_build kw_doctor kwdt_model qemu_smp kwsize; do
    python3 -B "tests/tools/test_$test.py"
done

# Only CI reuses the binary cache. Local runs must pick up edits through Ninja.
# 로컬 실행에서는 Ninja가 소스 변경을 반영하도록 한다. 바이너리 캐시는 CI에서만 쓴다.
binary="$PWD/build/kwqemu/build/qemu-system-arm"
if [ "${GITHUB_ACTIONS:-}" = true ] && [ -x "$binary" ]; then
    export KW_QEMU_SMP="$binary"
fi
KW_QEMU_SMP=$(python3 -B scripts/kwqemu_build.py --jobs "${CMAKE_BUILD_PARALLEL_LEVEL:-4}" --vblank)
export KW_QEMU_SMP
"$KW_QEMU_SMP" --version
python3 -B scripts/kw doctor --require qemu_m3_c16
if ! ctest --test-dir "$board" -L '^qemu$' --no-tests=error --output-on-failure -V >build/qemu16.log 2>&1; then
    cat build/qemu16.log
    exit 1
fi
# A removed test must not turn a regression into a green build.
# 핵심 시험이 삭제된 경우에도 성공으로 표시하지 않는다.
for name in deadline planted_deadline pressure_icount policy_icount urgent_icount vsync vsync_late \
            vblank vblank_mt vblank_cpu vblank_stream routes_icount irq_shell fan cost; do
    grep -E "qemu[.]smp_$name +[.]+ +Passed" build/qemu16.log
done
grep -E 'median=|ok +vblank|planted pressure bug|tests passed' build/qemu16.log
