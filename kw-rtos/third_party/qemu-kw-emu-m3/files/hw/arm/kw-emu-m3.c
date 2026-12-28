/*
 * kw-emu-m3: up to 16 Cortex-M3 cores that share one memory
 * kw-emu-m3: 메모리 하나를 함께 쓰는 Cortex-M3 코어 최대 16개
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * An invented chip for running multi-core firmware; no silicon has this
 * map. It follows hw/arm/mps2.c (one core) and hw/arm/armsse.c (several
 * containers with one CPU each).
 * 멀티코어 펌웨어를 실행하려고 만든 가상의 칩이다. 이 메모리 맵을 쓰는 실제
 * 칩은 없다. 단일 코어는 hw/arm/mps2.c를, CPU를 하나씩 담은 컨테이너 여러
 * 개는 hw/arm/armsse.c를 따랐다.
 *
 *   0x00000000  ROM         16 KB
 *   0x10000000  code RAM    property code-ram-size
 *   0x20000000  data RAM    property data-ram-size
 *   0x40000000  console     +0 W  output: the low byte
 *                           +4 W  ends the run; the value is the exit code
 *                           +8 R  oldest input byte, 0 without one
 *                           +12 R bit 0: input waits, bit 1: always 1
 *   0x40001000  SMP block   +0 R  number of the reading core
 *                           +4 R  number of cores
 *                           +8 W  1 << core: pends line ipi-irq there
 *                           +12   only with ipi-ack=on: R the requests,
 *                                 W 1 << core takes one back
 *   0x40002000  lock cell   R: 1 and the cell is taken, or 0; W: frees it
 *
 * All cores leave reset together and start through the vector table at 0:
 * the program there tells them apart. Each has its own NVIC, SysTick, MPU.
 * 모든 코어는 동시에 리셋에서 나와 주소 0의 벡터 표로 시작한다. 그 자리의
 * 프로그램이 코어를 구별한다. NVIC, SysTick, MPU는 코어마다 따로 있다.
 *
 * There is no migration state: savevm and migration are not supported.
 * 이주 상태를 두지 않으므로 savevm과 마이그레이션은 지원하지 않는다.
 */

#include "qemu/osdep.h"
#include "qemu/units.h"
#include "qemu/error-report.h"
#include "qapi/error.h"
#include "hw/core/boards.h"
#include "hw/core/clock.h"
#include "hw/core/cpu.h"
#include "hw/core/irq.h"
#include "hw/core/qdev-clock.h"
#include "hw/core/qdev-properties.h"
#include "hw/core/sysbus.h"
#include "hw/arm/armv7m.h"
#include "hw/arm/boot.h"
#include "chardev/char-fe.h"
#include "system/address-spaces.h"
#include "system/reset.h"
#include "system/runstate.h"
#include "system/system.h"
#include "target/arm/cpu-qom.h"

#define KW_MAX_CORES 16
#define KW_NUM_IRQ   32
#define KW_FIFO_SIZE 16

#define KW_ROM_BASE      0x00000000
#define KW_ROM_SIZE      (16 * KiB)
#define KW_CODE_RAM_BASE 0x10000000
#define KW_DATA_RAM_BASE 0x20000000
#define KW_CONSOLE_BASE  0x40000000
#define KW_SMP_BASE      0x40001000
#define KW_LOCK_BASE     0x40002000

#define TYPE_KW_EMU_M3_MACHINE MACHINE_TYPE_NAME("kw-emu-m3")
OBJECT_DECLARE_SIMPLE_TYPE(KwEmuM3State, KW_EMU_M3_MACHINE)

struct KwEmuM3State {
    MachineState parent_obj;

    ARMv7MState armv7m[KW_MAX_CORES];
    /*
     * A region can sit in one container only, and every core puts its own
     * PPB over what it is given: cores 1.. get an alias of the whole map.
     * 리전은 컨테이너 하나에만 들어갈 수 있고 코어마다 받은 메모리 위에 자기
     * PPB를 얹는다. 그래서 코어 1부터는 전체 맵의 별칭을 받는다.
     */
    MemoryRegion alias[KW_MAX_CORES];
    MemoryRegion rom, code_ram, data_ram, console, smp, lock;
    Clock *cpuclk;

    CharFrontend chr;
    uint8_t fifo[KW_FIFO_SIZE];
    unsigned fifo_head, fifo_used;
    bool ended;

    uint32_t requests;
    bool taken;

    uint32_t cpu_hz, code_ram_size, data_ram_size, ipi_irq;
    bool ipi_ack;
};

/*
 * The handlers below run under the BQL, so each access is one step for all
 * cores.
 * 아래 핸들러는 BQL을 잡고 실행되므로 접근 하나하나가 모든 코어에 대해
 * 원자적이다.
 */

static int kw_console_can_receive(void *opaque)
{
    KwEmuM3State *s = opaque;

    return KW_FIFO_SIZE - s->fifo_used;
}

static void kw_console_receive(void *opaque, const uint8_t *buf, int size)
{
    KwEmuM3State *s = opaque;

    while (size-- > 0 && s->fifo_used < KW_FIFO_SIZE) {
        s->fifo[(s->fifo_head + s->fifo_used++) % KW_FIFO_SIZE] = *buf++;
    }
}

static uint64_t kw_console_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;
    uint8_t byte;

    switch (addr) {
    case 8:
        if (!s->fifo_used) {
            return 0;
        }
        byte = s->fifo[s->fifo_head];
        s->fifo_head = (s->fifo_head + 1) % KW_FIFO_SIZE;
        s->fifo_used--;
        qemu_chr_fe_accept_input(&s->chr);
        return byte;
    case 12:
        return s->fifo_used ? 3 : 2;
    default:
        return 0;
    }
}

static void kw_console_write(void *opaque, hwaddr addr, uint64_t value,
                             unsigned size)
{
    KwEmuM3State *s = opaque;
    uint8_t byte = value;

    /*
     * The cores run on for a moment after the end: nothing they do then
     * counts.
     * 종료 요청 뒤에도 코어는 잠시 더 실행된다. 그동안 한 일은 무시한다.
     */
    if (s->ended) {
        return;
    }
    if (addr == 0) {
        qemu_chr_fe_write_all(&s->chr, &byte, 1);
    } else if (addr == 4) {
        s->ended = true;
        fprintf(stderr, "kw-emu-m3: exit 0x%08" PRIx32 "\n", (uint32_t)value);
        qemu_system_shutdown_request_with_code(
            SHUTDOWN_CAUSE_GUEST_SHUTDOWN,
            (uint32_t)value == 0 ? 0 : byte ? byte : 1);
    }
}

static uint64_t kw_smp_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;

    switch (addr) {
    case 0:
        return current_cpu ? current_cpu->cpu_index : 0;
    case 4:
        return MACHINE(s)->smp.cpus;
    case 12:
        return s->requests;
    default:
        return 0;
    }
}

static void kw_smp_write(void *opaque, hwaddr addr, uint64_t value,
                         unsigned size)
{
    KwEmuM3State *s = opaque;
    uint32_t set = value;

    if (addr == 12) {
        s->requests &= ~set;
    } else if (addr == 8) {
        if (s->ipi_ack) {
            /* a request that is still there is not a new one */
            /* 아직 남아 있는 요청은 새 요청이 아니다 */
            set &= ~s->requests;
            s->requests |= set;
        }
        for (int i = 0; i < MACHINE(s)->smp.cpus; i++) {
            if (set >> i & 1) {
                /* the NVIC keeps the pending bit of the edge */
                /* NVIC가 에지의 대기 비트를 보관한다 */
                qemu_irq_pulse(qdev_get_gpio_in(DEVICE(&s->armv7m[i]),
                                                s->ipi_irq));
            }
        }
    }
}

static uint64_t kw_lock_read(void *opaque, hwaddr addr, unsigned size)
{
    KwEmuM3State *s = opaque;
    bool got = !s->taken;

    s->taken = true;
    return got;
}

static void kw_lock_write(void *opaque, hwaddr addr, uint64_t value,
                          unsigned size)
{
    KwEmuM3State *s = opaque;

    s->taken = false;
}

static const MemoryRegionOps kw_console_ops = {
    .read = kw_console_read,
    .write = kw_console_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps kw_smp_ops = {
    .read = kw_smp_read,
    .write = kw_smp_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
};

static const MemoryRegionOps kw_lock_ops = {
    .read = kw_lock_read,
    .write = kw_lock_write,
    .endianness = DEVICE_LITTLE_ENDIAN,
    .valid.min_access_size = 4,
    .valid.max_access_size = 4,
};

static void kw_emu_m3_reset(void *opaque)
{
    KwEmuM3State *s = opaque;

    s->requests = 0;
    s->taken = false;
}

static void kw_make_ram(KwEmuM3State *s, MemoryRegion *mr, const char *name,
                        hwaddr base, uint32_t size)
{
    memory_region_init_ram(mr, NULL, name, size, &error_fatal);
    memory_region_add_subregion(get_system_memory(), base, mr);
}

static void kw_emu_m3_init(MachineState *machine)
{
    KwEmuM3State *s = KW_EMU_M3_MACHINE(machine);
    MemoryRegion *sysmem = get_system_memory();

    if (s->ipi_irq >= KW_NUM_IRQ) {
        error_report("ipi-irq must be below %d", KW_NUM_IRQ);
        exit(1);
    }
    if (!s->cpu_hz) {
        error_report("cpu-hz must not be 0");
        exit(1);
    }
    if (!s->code_ram_size || s->code_ram_size > 256 * MiB ||
        !s->data_ram_size || s->data_ram_size > 256 * MiB) {
        error_report("code-ram-size and data-ram-size: 1 byte to 256 MB");
        exit(1);
    }

    memory_region_init_rom(&s->rom, NULL, "kw.rom", KW_ROM_SIZE, &error_fatal);
    memory_region_add_subregion(sysmem, KW_ROM_BASE, &s->rom);
    kw_make_ram(s, &s->code_ram, "kw.code-ram", KW_CODE_RAM_BASE,
                s->code_ram_size);
    kw_make_ram(s, &s->data_ram, "kw.data-ram", KW_DATA_RAM_BASE,
                s->data_ram_size);

    memory_region_init_io(&s->console, OBJECT(s), &kw_console_ops, s,
                          "kw.console", 0x10);
    memory_region_add_subregion(sysmem, KW_CONSOLE_BASE, &s->console);
    memory_region_init_io(&s->smp, OBJECT(s), &kw_smp_ops, s, "kw.smp",
                          s->ipi_ack ? 0x10 : 0xc);
    memory_region_add_subregion(sysmem, KW_SMP_BASE, &s->smp);
    memory_region_init_io(&s->lock, OBJECT(s), &kw_lock_ops, s, "kw.lock", 4);
    memory_region_add_subregion(sysmem, KW_LOCK_BASE, &s->lock);

    if (serial_hd(0)) {
        qemu_chr_fe_init(&s->chr, serial_hd(0), &error_fatal);
        qemu_chr_fe_set_handlers(&s->chr, kw_console_can_receive,
                                 kw_console_receive, NULL, NULL, s, NULL,
                                 true);
    }

    s->cpuclk = clock_new(OBJECT(machine), "CPUCLK");
    clock_set_hz(s->cpuclk, s->cpu_hz);

    /* In the order of the cores: cpu_index is the number of the core. */
    /* 코어 순서대로 만든다. cpu_index가 곧 코어 번호다. */
    for (int i = 0; i < machine->smp.cpus; i++) {
        g_autofree char *name = g_strdup_printf("armv7m%d", i);
        MemoryRegion *view = sysmem;
        DeviceState *dev;

        if (i) {
            g_autofree char *alias = g_strdup_printf("kw.view%d", i);

            memory_region_init_alias(&s->alias[i], OBJECT(s), alias, sysmem,
                                     0, UINT64_MAX);
            view = &s->alias[i];
        }
        object_initialize_child(OBJECT(s), name, &s->armv7m[i], TYPE_ARMV7M);
        dev = DEVICE(&s->armv7m[i]);
        qdev_prop_set_uint32(dev, "num-irq", KW_NUM_IRQ);
        qdev_prop_set_uint8(dev, "num-prio-bits", 3);
        qdev_prop_set_string(dev, "cpu-type", machine->cpu_type);
        qdev_prop_set_bit(dev, "enable-bitband", false);
        qdev_connect_clock_in(dev, "cpuclk", s->cpuclk);
        object_property_set_link(OBJECT(dev), "memory", OBJECT(view),
                                 &error_abort);
        sysbus_realize(SYS_BUS_DEVICE(dev), &error_fatal);
    }

    qemu_register_reset(kw_emu_m3_reset, s);
    for (int i = 0; i < machine->smp.cpus; i++) {
        /* without a file name this only registers the reset of the core */
        /* 파일 이름이 없으면 코어의 리셋만 등록한다 */
        armv7m_load_kernel(s->armv7m[i].cpu,
                           i ? NULL : machine->kernel_filename,
                           KW_ROM_BASE, KW_ROM_SIZE);
    }
}

static bool kw_get_ipi_ack(Object *obj, Error **errp)
{
    return KW_EMU_M3_MACHINE(obj)->ipi_ack;
}

static void kw_set_ipi_ack(Object *obj, bool value, Error **errp)
{
    KW_EMU_M3_MACHINE(obj)->ipi_ack = value;
}

static void kw_emu_m3_instance_init(Object *obj)
{
    KwEmuM3State *s = KW_EMU_M3_MACHINE(obj);

    s->cpu_hz = 100000000;
    s->code_ram_size = 128 * KiB;
    s->data_ram_size = 64 * KiB;
    s->ipi_irq = 31;
    object_property_add_uint32_ptr(obj, "cpu-hz", &s->cpu_hz,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "code-ram-size", &s->code_ram_size,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "data-ram-size", &s->data_ram_size,
                                   OBJ_PROP_FLAG_READWRITE);
    object_property_add_uint32_ptr(obj, "ipi-irq", &s->ipi_irq,
                                   OBJ_PROP_FLAG_READWRITE);
}

static void kw_emu_m3_class_init(ObjectClass *oc, const void *data)
{
    static const char * const valid_cpu_types[] = {
        ARM_CPU_TYPE_NAME("cortex-m3"),
        NULL
    };
    MachineClass *mc = MACHINE_CLASS(oc);

    mc->desc = "kw virtual chip: up to 16 Cortex-M3 cores";
    mc->init = kw_emu_m3_init;
    mc->min_cpus = 1;
    mc->default_cpus = KW_MAX_CORES;
    mc->max_cpus = KW_MAX_CORES;
    mc->default_cpu_type = ARM_CPU_TYPE_NAME("cortex-m3");
    mc->valid_cpu_types = valid_cpu_types;
    mc->no_floppy = 1;
    mc->no_cdrom = 1;
    mc->no_parallel = 1;
    object_class_property_add_bool(oc, "ipi-ack", kw_get_ipi_ack,
                                   kw_set_ipi_ack);
    object_class_property_set_description(oc, "ipi-ack",
        "The SMP block keeps a request until its core takes it back");
}

static const TypeInfo kw_emu_m3_info = {
    .name = TYPE_KW_EMU_M3_MACHINE,
    .parent = TYPE_MACHINE,
    .instance_size = sizeof(KwEmuM3State),
    .instance_init = kw_emu_m3_instance_init,
    .class_init = kw_emu_m3_class_init,
};

static void kw_emu_m3_register_types(void)
{
    type_register_static(&kw_emu_m3_info);
}

type_init(kw_emu_m3_register_types)
