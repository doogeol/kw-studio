#!/usr/bin/env bash
# Run from kw-rtos. Use verify after the full qemu_m3_c16 build, in CI or locally.
# kw-rtos에서 실행한다. CI와 로컬 모두 qemu_m3_c16 전체 빌드 후 verify를 사용한다.
set -euo pipefail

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
# CTest alone would reuse the previous ELF after a source edit.
# CTest가 수정 전 이미지를 실행하지 않도록 먼저 증분 빌드한다.
cmake --build "$board" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
python3 -B tests/emu/qemu/check_smp_vectors.py "$board/images"
baseline=doc/SIZES.md
if [ -n "${BASE_COMMIT:-}" ] && git show "$BASE_COMMIT:kw-rtos/doc/SIZES.md" >build/base-sizes.md; then
    baseline=build/base-sizes.md
fi
python3 -B scripts/kwsize.py headroom --md "$baseline" "$board"/images/*/size.json >build/headroom.md
cat build/headroom.md
if [ -n "${GITHUB_STEP_SUMMARY:-}" ]; then
    cat build/headroom.md >>"$GITHUB_STEP_SUMMARY"
fi

for test in ci_file kwqemu_build kw_doctor kwdt_model kwdt_golden device_types qemu_smp kwsize; do
    python3 -B "tests/tools/test_$test.py"
done

# The console image does not link the flash and DMA drivers. Check their size and cycle budgets separately.
# 셸 이미지에 포함되지 않는 플래시와 DMA 드라이버의 코드 크기와 사이클 한도를 별도로 확인한다.
python3 -B tests/tools/test_zero_cost.py DmaGuardMake EmmcGuardMake SpiGuardMake
python3 -B tests/emu/test_dma_pl330_m0.py

# Check the thread and IRQ stacks, then require each injected fault to fail for the expected reason. Reject CTest skips.
# 스레드와 IRQ 스택을 확인한 다음 각 결함이 예상한 이유로 검출되는지도 본다. CTest가 건너뛴 실행은 통과로 세지 않는다.
for model in emu_m0 emu_m3; do
    drv="build/qemu16-$model"
    cmake -S . -B "$drv" -G Ninja -DKW_BOARD="$model"
    cmake --build "$drv" --target kern_stub drv_1 drv_2 drv_dma --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
    ctest --test-dir "$drv" -R '^emu[.]drv_(1|2|dma|planted)$' --no-tests=error -V -j1 2>&1 | tee "$drv/drivers.log"
    for image in drv_1 drv_2 drv_dma drv_planted; do
        grep -Eq "emu[.]${image} +[.]+ +Passed" "$drv/drivers.log"
    done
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
"$KW_QEMU_SMP" -machine kw-emu-m3,help | grep -F "mt-yield="
python3 -B scripts/kw doctor --require qemu_m3_c16
# The shared scheduler suite also runs as freestanding firmware. Exercise
# it with the same QEMU binary, without installing a second emulator.
# 호스트와 공유하는 스케줄러 시험을 ARM 펌웨어로도 빌드한다.
# 16코어용으로 빌드한 QEMU에서 단일 코어 MPS2 보드를 함께 실행한다.
if [ "${GITHUB_ACTIONS:-}" = true ]; then
    (
        export PATH="$(dirname "$KW_QEMU_SMP"):$PATH"
        suite=build/qemu16-sched
        cmake -S . -B "$suite" -G Ninja -DKW_BOARD=qemu_m3
        cmake --build "$suite" --target kern_suite_sched --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
        ctest --test-dir "$suite" -R '^qemu[.]kern_suite_sched$' --no-tests=error -V -j1 \
            2>&1 | tee build/qemu16-sched.log
        grep -E 'qemu[.]kern_suite_sched +[.]+ +Passed' build/qemu16-sched.log
    )
fi

# Publish the first failing case before the runner can time out on later stress cases.
# 이후 스트레스 시험에서 CI 제한 시간을 넘기기 전에 첫 실패 기록을 남긴다.
flags=(--output-on-failure -V -j1)
if [ "${GITHUB_ACTIONS:-}" = true ]; then
    flags+=(--stop-on-failure)
fi
ctest --test-dir "$board" -L '^qemu$' --no-tests=error "${flags[@]}" 2>&1 | tee build/qemu16.log
# A removed test must not turn a regression into a green build.
# 핵심 시험이 삭제된 경우에도 성공으로 표시하지 않는다.
for name in deadline planted_deadline pressure_icount policy_icount urgent_icount urgent_mt urgent_stall urgent_noslice \
            app_native_mt stress_native_mt planted_atomic planted_no_lock planted vsync vsync_late vblank vblank_mt vblank_cpu vblank_stream \
            vblank_recover vblank_recover_mt routes_icount irq_shell fan fan_mt cost; do
    grep -E "qemu[.]smp_$name +[.]+ +Passed" build/qemu16.log
done
for name in sem irq locks trig; do
    grep -E "doc[.]$name +[.]+ +Passed" build/qemu16.log
done
grep -F '100% tests passed' build/qemu16.log
