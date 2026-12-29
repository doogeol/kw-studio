#!/usr/bin/env python3
"""Do the programs of tests/target/qemu find what they are made for? Each row plants one defect in one source file of
arch/arm or of a driver, compiles that file with the exact command line of an image, links the image again with the object in the place of
the right one and runs it with the arguments of its test: the run has to fail.

  planted.py MACHINE BUILD-TREE COMPILER [ROW...]        ROW: numbers of the rows to run; default: all that fit the CPU

Nothing in the build tree changes. Exit status: 0 every defect was noticed, 1 one was not, 2 a row does not fit the source any
more, 77 no qemu-system-arm."""
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(HERE)))
sys.path.insert(0, HERE)
import run_qemu                                                                 # noqa: E402

# what is wrong, image, file, text, text in its place, arguments of run_qemu.py; the last ones need an FPU
# 잘못된 점, 이미지, 파일, 원문, 대체문, run_qemu.py의 인수 순이다. 마지막 사례들에는 FPU가 필요하다.
APP, EDGE = {'expect': 'started:1,stage:3'}, {'expect': 'failed_at:0'}
V7M, FAULT, MPU = 'arch/arm/kw_arm_v7m.S', 'arch/arm/kw_arm_fault.c', 'arch/arm/kw_arm_mpu.c'
MMC = 'drivers/mmc/mmc_core.c'
DEFECTS = [
    ('a switch forgets r11', 'kern_app', 'V7M-INTEGER', None, None, APP),
    ('handlers keep the call chain of the boot code on their stack', 'kern_app', 'arch/arm/kw_arm_start.S', 'msr   msp, r0 ', 'nop ', APP),
    ('SysTick and PendSV keep the most urgent priority', 'kern_cpu', 'arch/arm/kw_arm_port.c', 'SCB_SHPR3 |= 0xFFFF0000u;', '', EDGE),
    ('the table of the image is not installed', 'kern_layout_moved', 'arch/arm/kw_arm_reset.S', 'str   r2, [r1, #0]\n    dsb', 'dsb',
     {'block': 'no', 'entry': 'reset'}),
    ('the fault exceptions stay off', 'kern_faults_0', 'arch/arm/kw_arm_port.c', 'SCB_SHCSR |= 7u << 16;', '', EDGE),
    ('the status of a fault is not cleared', 'kern_faults_0', FAULT, 'SCB_CFSR = f.cfsr;', '', EDGE),
    ('the pad word of a frame is forgotten', 'kern_faults_0', FAULT, '(frame[7] >> 9) & 1u ? 4u : 0u', '0u', EDGE),
    ('a line that the kernel cannot mask is accepted', 'kern_mask_basepri', 'arch/arm/kw_arm_irq.c',
     '< KW_CFG_KERNEL_IRQ_PRIO)', '< 0)', EDGE),
    ('the stack guard is off', 'kern_guard_1', MPU, '| size | 1u;', '| size | 0u;', {'expect': 'faults:5,overflows:5'}),
    ('a thread without room for a switch stops the system', 'kern_edge', FAULT, 'in_switch_save(frame[6])', '0', EDGE),
    ('PRIMASK does not count where the kernel masks with BASEPRI', 'kern_faults_basepri_6', FAULT, 'mask |= i;', 'mask = i;', EDGE),
    ('BASEPRI does not count where the kernel masks with PRIMASK', 'kern_faults_6', FAULT, 'mask |= i;', '', EDGE),
    ('an NMI is a fault of the thread', 'kern_faults_4', FAULT, 'mask != 0 || ipsr < 3u', 'mask != 0', EDGE),
    ('the fault entry takes the wrong bit for the stack', 'kern_faults_7', V7M, 'tst   lr, #4 ', 'tst   lr, #8 ', EDGE),
    ('a frame that a bus error kept from memory is taken as good', 'kern_faults_0', FAULT, '(1u << 4) | (1u << 12)', '1u << 4', EDGE),
    ('the record has no address of an MPU fault', 'kern_faults_0', FAULT, 'f.mmfar = SCB_MMFAR;', '', EDGE),
    ('regions of an earlier stage stay on', 'kern_guard_1', MPU, 'MPU_RNR = i;\n        MPU_RASR = 0;', '', {'expect': 'faults:5,overflows:5'}),
    ('a byte that came before the receive interrupt starts no handler', 'kern_uart_early', 'drivers/serial/cmsdk_uart.c',
     'kw_serial_rx_start(dev); ', '(void)0; ', {'input': 'abcdef', **EDGE}),
    ('a command that no eMMC is sent goes through the door', 'kern_mmc_guard', MMC, 'rule != 0u && (req->flags', '(req->flags', EDGE),
    ('the door does not know the end of an eMMC', 'kern_mmc_guard', MMC, 'kw_seal_ok(top) && kw_span_ok(block, n, top->v)', 'kw_seal_ok(top)', EDGE),
    ('the pass of one thread is good for all', 'kern_mmc_guard', MMC, '(uint32_t)(uintptr_t)me ^', '(uint32_t)(me == NULL) ^', EDGE),
    ('the pass of an eMMC host is always open', 'kern_mmc_guard', MMC, 'mmc_doors[row].pass == mmc_pass_open(row, kw_thread_self())', 'mmc_doors[row].pass != 1u', EDGE),
    ('the pass of an eMMC host is good for more than one operation', 'kern_mmc_guard', MMC, '            mmc_doors[row].pass = 0u;', '            kw_barrier();', EDGE),
    ('anybody starts an eMMC host that is in use', 'kern_mmc_guard', MMC, '(kw_dev_state(host) == KW_DEV_STARTING ||', '(1 ||', EDGE),
    ('STKALIGN stays as the reset left it', 'kern_faults_0', 'arch/arm/kw_arm_port.c', 'SCB_CCR |= 1u << 9;', '', EDGE),
]
# Machine netduino2, whose serial driver is another one, and whose accesses never end in a bus error.
# netduino2 머신은 다른 시리얼 드라이버를 쓰며 어떤 접근에서도 버스 오류가 나지 않는다.
STM32 = 'drivers/serial/stm32_usart.c'
DEFECTS_STM32 = [
    ('the receive interrupt never goes on', 'kern_uart_early', STM32, 'on ? STM32_USART_CR1_RXNEIE : 0u', '0u', {'input': 'abcdef', **EDGE}),
    ('the transmit interrupt never goes on', 'kern_uart_512', STM32, 'on ? STM32_USART_CR1_TXEIE : 0u', '0u', {'input': 'x\\n', **EDGE}),
    ('the handler forgets the receiver', 'kern_uart_512', STM32, '(st & RX_ANY) != 0u) {', '(st & RX_ANY) > 0xFFu) {', {'input': 'x\\n', **EDGE}),
]
DEFECTS_FPU = [
    ('a switch forgets s16 to s31', 'kern_fpu', V7M, 'vstmdbeq r0!, {s16-s31} ', 'subeq    r0, #64 ', EDGE),
    ('every thread is resumed as one without FP context', 'kern_fpu', V7M, 'msr      psp, r0\n', 'msr      psp, r0\n    orr      lr, #0x10\n', EDGE),
    ('a lazy save into the frame of a dead thread stays open', 'kern_fpu', FAULT,
     'SCB_FPCCR &= ~1u;               /* LSPACT: no lazy save into the dead frame */', '', EDGE),
    ('the guard is narrower than a frame with FP registers', 'kern_edge', MPU, 'if (t->stack_base) {', 'if (0) {', EDGE),
    ('the frame of a thread with FP context is measured too short', 'kern_fpu', FAULT, 'below = 104u;', 'below = 96u;', EDGE),
    ('the registers s16 to s31 of a failed switch are not counted', 'kern_edge', FAULT, '? 4u : 68u', '? 4u : 4u', EDGE),
    ('an FPU that an earlier stage has switched on stays on', 'kern_faults_nofpu', 'arch/arm/kw_arm_boot.c', 'SCB_CPACR &= ~(0xFu << 20);', '',
     {'entry': 'bench_entry', **EDGE}),
    ('the FPU stays off', 'kern_fpu', 'arch/arm/kw_arm_boot.c', 'SCB_CPACR |= 0xFu << 20;', '', EDGE),
]


def must(command):
    r = subprocess.run(command, capture_output=True, text=True, timeout=120)
    if r.returncode:
        sys.exit(' '.join(command)[-300:] + '\n' + r.stderr[-2000:])


def words(path):
    with open(path, encoding='utf-8') as f:
        return f.read().split('\n')[:-1]


def plant(tree, compiler, row, fpu, out, *, wrapper=None):
    """Links the image of a row with its defect; returns the new ELF file."""
    _, image, file, old, new, _ = row
    if file == 'V7M-INTEGER':                   # the two forms of the switch have one line each for these registers
                                                # 두 형태의 switch 모두 이 레지스터들을 한 줄씩 처리한다.
        file, old, new = V7M, *(('stmdb    r0!, {r4-r11, lr} ', 'stmdb    r0!, {r4-r10, lr}\n    sub      r0, #4 ') if fpu else
                                ('stmdb r0!, {r4-r11} ', 'stmdb r0!, {r4-r10}\n    sub   r0, #4 '))
    folder = os.path.join(tree, 'images', image)
    with open(os.path.join(ROOT, file), encoding='utf-8') as f:
        text = f.read()
    if text.count(old) != 1:
        print(f'{file}: {text.count(old)} places for the defect "{row[0]}", expected one: "{old.strip()}"')
        sys.exit(2)
    source = os.path.join(out, os.path.basename(file))
    with open(source, 'w', encoding='utf-8') as f:
        f.write(text.replace(old, new))
    flags = [w for w in words(os.path.join(folder, 'cflags.txt'))]
    beside = ['-I' + os.path.join(ROOT, os.path.dirname(file))]
    # Resolve the wrapper's quoted include in this directory, beside the patched source.
    # 관찰 코드가 임시 폴더의 수정된 소스를 포함하도록 같은 폴더에 둔다.
    unit = shutil.copyfile(wrapper, os.path.join(out, 'watch.c')) if wrapper else source
    must([compiler, *flags, *beside, '-Wno-unused', '-Wno-type-limits', '-c', unit, '-o', source + '.o'])
    objects = words(os.path.join(folder, 'objects.txt'))
    changed = [source + '.o' if o.endswith(f'/{file}.obj') else o if os.path.isabs(o) else os.path.join(tree, o) for o in objects]
    if changed.count(source + '.o') != 1:
        print(f'{image} has no object of {file}')
        sys.exit(2)
    # What the runner reads beside an ELF file, and the same link as in kw_add_image().
    # 실행기가 ELF 파일 외에 읽는 내용과 kw_add_image()에서와 같은 링크 방식이다.
    os.makedirs(os.path.join(out, 'gen'), exist_ok=True)
    for name in ('devicetree_facts.h', 'devicetree_generated.h'):
        shutil.copy(os.path.join(folder, 'gen', name), os.path.join(out, 'gen'))
    shutil.copy(os.path.join(folder, 'kw_autoconf.cmake'), out)
    elf = os.path.join(out, image + '.elf')
    must([compiler, *(w for w in flags if w.startswith('-m')), '-nostdlib', '-nostartfiles', '-Wl,--gc-sections',
          '-Wl,--sort-section=alignment', '-Wl,-T' + os.path.join(folder, 'image.ld'), *changed, '-lgcc', '-o', elf])
    must([os.path.join(os.path.dirname(compiler), os.path.basename(compiler).replace('gcc', 'objcopy')), '-O', 'binary', elf,
          elf[:-4] + '.bin'])
    return elf


def main(args):
    if len(args) < 3:
        print(__doc__)
        return 2
    machine, tree, compiler, only = args[0], os.path.abspath(args[1]), shutil.which(args[2]), [int(n) for n in args[3:]]
    if not shutil.which(run_qemu.QEMU):
        print(f'no {run_qemu.QEMU}')
        return 77
    fpu = os.path.isdir(os.path.join(tree, 'images', 'kern_fpu'))
    missed = 0
    rows = DEFECTS + (DEFECTS_FPU if fpu else [])
    if machine == 'netduino2':                          # what needs no bus error and no other image of the MPS2
                                                        # 버스 오류도 MPS2의 다른 이미지도 필요 없는 테스트
        rows = [r for r in DEFECTS if r[1] in ('kern_app', 'kern_guard_1', 'kern_edge', 'kern_mmc_guard')] + DEFECTS_STM32
    for n, row in enumerate(rows, 1):
        if only and n not in only:
            continue
        with tempfile.TemporaryDirectory(prefix='kwplant-') as out:
            image = run_qemu.Image(plant(tree, compiler, row, fpu, out))
            wrong, _ = run_qemu.one_run(machine, image, {'limit': '3', **row[5]}, 5)
        missed += not wrong
        print(f'{"noticed" if wrong else "MISSED "} {n:2} {row[0]}: {wrong[0][:110] if wrong else "the run was good"}', flush=True)
    return 1 if missed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
