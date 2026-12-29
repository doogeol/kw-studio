#!/usr/bin/env python3
"""Tests of the devicetree generator, part 2: bindings, selection, checks of a board, order, outputs.
Every mistake is pinned with its exact message in kwdt_messages.txt. Run with --list to print them.
dt_bindings/ has bindings that only these tests use."""
import json
import os
import random
import re
import shutil
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'scripts'))
from kwdt import DtError
from kwdt.binding import emit_dtcfg, id_text, load_bindings, load_classes
from kwdt.emit import emit, write_if_changed
from kwdt.model import Generator
from kwdt.parser import parse_files, parse_text
from kwid import id32

ROOTS = [os.path.join(ROOT, 'dts', 'bindings'), os.path.join(HERE, 'dt_bindings')]
CLASSES = load_classes(ROOTS, ROOT)
BINDINGS = load_bindings(ROOTS, CLASSES, ROOT)
HEAD = '/dts-v1/;\n'

# A memory that /chosen does not name, with one property more.
# /chosen에서 지정하지 않은 메모리에 속성 하나를 추가했다.
RAM = 'm2: memory@30000000 { device_type = "memory"; reg = <0x30000000 0x1000>; %s };'
# A small valid board: BOARD % (extra root text, uart text, extra soc text). Each case below is a change to it.
# 작고 유효한 보드다. BOARD % (루트 추가 텍스트, uart 텍스트, soc 추가 텍스트) 형식이며 아래 사례들은 이를 변형한다.
BOARD = """/ { #address-cells = <1>; #size-cells = <1>; kw,placeholder;
  osc: clock-1 { compatible = "fixed-clock"; #clock-cells = <0>; clock-frequency = <1000000>; };
  code: memory@10000000 { reg = <0x10000000 0x20000>; };
  %s
  soc { compatible = "simple-bus"; #address-cells = <1>; #size-cells = <1>; ranges; interrupt-parent = <&ic>;
    ic: interrupt-controller@e000e100 { compatible = "arm,v7m-nvic"; reg = <0xe000e100 0xc00>;
        interrupt-controller; #interrupt-cells = <2>; arm,num-irq-priority-bits = <3>; };
    clkc: clock-controller@40000000 { compatible = "kw,placeholder-clkc"; reg = <0x40000000 0x1000>;
        #clock-cells = <1>; clocks = <&osc>; };
    uart0: serial@40001000 { compatible = "kw,placeholder-uart"; reg = <0x40001000 0x1000>;
        interrupts = <1 2>; clocks = <&clkc 1>; %s };
    %s
  };
};
/ { chosen { kw,code-ram = &code; }; };"""
I2C = """i2c0: i2c@40003000 { compatible = "kw,placeholder-i2c"; reg = <0x40003000 0x1000>; interrupts = <3 2>;
        clocks = <&clkc 3>; #address-cells = <1>; #size-cells = <0>; %s };"""
SPI = """spi0: spi@40004000 { compatible = "kw,placeholder-spi"; reg = <0x40004000 0x1000>; interrupts = <4 2>;
        clocks = <&clkc 4>; #address-cells = <1>; #size-cells = <0>;
        nor0: flash@0 { compatible = "jedec,spi-nor"; reg = <0>; spi-max-frequency = <1000000>; size = <0x100000>;
          partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>; %s }; }; };"""
DMA = ('dma0: dma-controller@40007000 { compatible = "arm,pl080"; reg = <0x40007000 0x1000>; interrupts = <7 1>;'
       ' clocks = <&clkc 7>; #dma-cells = <2>; %s };')
MMC = ('mmc@40005000 { compatible = "snps,dw-mshc"; reg = <0x40005000 0x1000>; interrupts = <5 1>;'
       ' clocks = <&clkc 5>, <&clkc 6>; clock-names = "biu", "ciu"; fifo-depth = <32>; %s };')
DMAUSER = ('mmc@40005000 { compatible = "kw,test-dma-user"; reg = <0x40005000 0x1000>; interrupts = <5 1>; %s };')
SDHCI = ('mmc@40006000 { compatible = "snps,dwcmshc-sdhci"; reg = <0x40006000 0x1000>; interrupts = <6 1>;'
         ' clocks = <&clkc 6>; clock-names = "core"; %s };')
WDT = 'w@40008000 { compatible = "kw,placeholder-wdt"; reg = <0x40008000 0x1000>; %s };'
IPI = 'ipi: ipi@4000b000 { compatible = "kw,placeholder-ipi"; reg = <0x4000b000 0x1000>; %s };'
TIMER = ('t: timer@40009000 { compatible = "kw,placeholder-timer"; reg = <0x40009000 0x1000>; interrupts = <9 2>;'
         ' clocks = <&clkc 9>; %s };')
DATA = 'data: memory@20000000 { reg = <0x20000000 0x8000>; }; chosen { kw,data-ram = &data; };'
TAB = 'tab: table { compatible = "kw,test-table"; #address-cells = <1>; #size-cells = <0>; %s };'
SPARSE = 'sp: sparse { compatible = "kw,test-sparse"; #address-cells = <1>; #size-cells = <0>; %s };'
GPIO = ('gpio: gpio@4000c000 { compatible = "kw,test-gpio"; reg = <0x4000c000 0x1000>; interrupts = <12 2>;'
        ' interrupt-controller; #interrupt-cells = <2>; };')
CPUS = ('cpus { #address-cells = <1>; #size-cells = <0>; cpu@0 { compatible = "arm,cortex-m3"; reg = <0>; };'
        ' cpu@1 { compatible = "arm,cortex-m3"; reg = <1>; %s }; };')
CTRL = 'compatible = "arm,v7m-nvic"; reg = <0xe000e100 0xc00>;'         # the controller of BOARD, for option swap
    # swap 옵션에 쓸 BOARD의 컨트롤러
BITS = 'arm,num-irq-priority-bits = <3>;'
V7 = CTRL + '\n        interrupt-controller; #interrupt-cells = <2>; ' + BITS         # the whole of it, and two others in its place
    # 전체를 바꾸고 그 자리에 다른 두 개를 넣는다.
V6 = 'compatible = "arm,v6m-nvic"; reg = <0xe000e100 0xc00>; interrupt-controller; #interrupt-cells = <2>;'
PLIC = V6.replace('arm,v6m-nvic', 'riscv,plic0') + ' riscv,ndev = <7>; riscv,max-priority = <7>;'
A = 'partition@0 { label = "a"; kw,index = <7>; reg = <0 0x1000>; };'
CARD = MMC % ('#address-cells = <1>; #size-cells = <0>; card@0 { compatible = "mmc-card"; reg = <0>; partitions {'
              ' compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>; ' + A.replace('"a"', '"fs"') + ' }; };')
# Bindings of a few cases below (option more).
# 아래 일부 사례의 바인딩이다(more 옵션).
NOR2 = {"compatible": "acme,nor", "driver": "acme_nor", "class": "flash", "on-bus": "spi", "partition-unit": 1,
        "fields": [{"name": "bus", "type": "dev", "parent": True, "class": "spi"}], "ignore": ["size", "spi-max-frequency"]}
# An eMMC host that knows the size of its card in bytes, and the card with one partition: BIG % (area, size).
# 카드 크기를 바이트 단위로 아는 eMMC 호스트와 파티션 하나를 둔 카드다. BIG % (영역, 크기) 형식이다.
SIZED = {'mmc/acme_mmc': {"compatible": "acme,mmc", "driver": "acme_mmc", "class": "mmc", "partition-unit": 512, "ignore": ["size"]}}
BIG = ('mmc@40006000 { compatible = "acme,mmc"; reg = <0x40006000 0x1000>; size = <1 0x1000>; #address-cells = <1>; #size-cells = <0>;'
       ' card@0 { compatible = "mmc-card"; reg = <0>; %s { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <2>;'
       ' partition@0 { label = "a"; kw,index = <0>; reg = <0 %s>; }; }; }; };')
CLK2 = {"compatible": "acme,clk2", "driver": "acme_clk", "class": "clock"}
ODD = {'none/odd': {"compatible": "acme,odd", "driver": "odd", "fields": [
    {"name": "second", "type": "addr", "reg": 1}, {"name": "ref", "type": "dev", "phandle": "acme,ref", "class": "serial"},
    {"name": "clk", "type": "dev", "phandles": "clocks", "entry": 0, "class": "clock"},
    {"name": "n", "type": "u8", "phandles": "clocks", "entry": 0, "cell": 1}]}}
MODE = {'none/mode': {"compatible": "acme,mode", "driver": "mode", "fields": [
    {"name": "mode", "type": "u8", "prop": "acme,mode", "map": [["slow", "SLOW"], ["fast", "FAST"]]}]}}
# An eMMC host that finds its clocks by name.
# 클록을 이름으로 찾는 eMMC 호스트다.
HOST = 'mmc@40006000 { compatible = "acme,host"; reg = <0x40006000 0x1000>; %s };'
NAMED = {'mmc/acme_host': {"compatible": "acme,host", "driver": "acme_host", "class": "mmc", "fields": [
    {"name": "res", "type": "res", "clock": "bus"}, {"name": "clk_core", "type": "clk", "clock": "core", "optional": True}]}}
# A device that cannot do without its DMA channel, and an SPI controller with two channels that it may have.
# DMA 채널이 필수인 장치와 채널 두 개를 선택적으로 쓸 수 있는 SPI 컨트롤러다.
NEEDS_DMA = {'test/acme_dma': {"compatible": "acme,dma-user", "driver": "acme_dma", "class": "test", "isr": True, "fields": [
    {"name": "res", "type": "res", "clock": None}, {"name": "dma", "type": "dev", "phandles": "dmas", "entry": "rx-tx", "class": "dma"}]}}
SPI_DMA = 's: spi@4000e000 { compatible = "kw,placeholder-spi"; reg = <0x4000e000 0x100>; clocks = <&clkc 4>; #address-cells = <1>; #size-cells = <0>; %s };'
QSPI = ('q: spi@4000f000 { compatible = "kw,placeholder-qspi"; reg = <0x4000f000 0x100>; interrupts = <11 2>; clocks = <&clkc 4>;'
        ' #address-cells = <1>; #size-cells = <0>; %s };')
# A device that is no eMMC on the bus of an eMMC host, and one at the address of a second host.
# eMMC 호스트 버스에 있는 eMMC가 아닌 장치와 두 번째 호스트 주소에 있는 장치다.
with open(os.path.join(ROOT, 'tests', 'drivers', 'mmc', 'bindings', 'mmc', 'mmcmod.json'), encoding='utf-8') as _f:
    LATE = {'mmc/mmcmod': json.load(_f)}
WIFI = {'none/wifi': {"compatible": "acme,wifi", "driver": "wifi", "on-bus": "mmc"}}
UART3 = 'tick@40006800 { compatible = "kw,placeholder-timer"; reg = <0x40006800 0x100>; interrupts = <9 2>; clocks = <&clkc 9>; };'
# A flash and a device that is none on the bus of an SPI controller, and a controller whose binding knows chip selects on pins.
# SPI 컨트롤러 버스의 플래시와 다른 종류의 장치, 핀을 통한 칩 선택을 바인딩에서 인식하는 컨트롤러다.
FLASH = 'n%d: flash@%x { compatible = "jedec,spi-nor"; reg = <%d>; spi-max-frequency = <1000000>; %s };'
OFF = 'status = "disabled";'
SENSOR = {'none/sensor': {"compatible": "acme,sensor", "driver": "sensor", "on-bus": "spi", "spi-mem": True,
                          "fields": [{"name": "cs", "type": "u8", "reg": 0, "local": True}]}}
SENSE = 'x%d: sensor@%x { compatible = "acme,sensor"; reg = <%d>; };'
PINS = {'spi/acme_spi': {"compatible": "acme,spi", "driver": "acme_spi", "class": "spi", "bus": "spi", "ignore": ["cs-gpios"],
                         "fields": [{"name": "flash_cs", "type": "flash-cs"}]}}
PINS_DMA = {'spi/acme_spi': dict(PINS['spi/acme_spi'], fields=PINS['spi/acme_spi']['fields'] + [
    {"name": "dma", "type": "dev", "phandles": "dmas", "entry": "rx-tx", "class": "dma", "optional": True}])}
DMA2 = DMA.replace('dma0:', 'dma1:').replace('40007000', '4000d000').replace('interrupts = <7 1>', 'interrupts = <13 1>')
# (what is wrong, (root text, uart text, soc text), options of the generator; swap: (old, new) in the whole text;
#  more: further binding files)
# (잘못된 점, (루트 텍스트, uart 텍스트, soc 텍스트), 생성기 옵션) 순이다. swap은 전체 텍스트의 (기존 값, 새 값), more는 추가
# 바인딩 파일이다.
BOARD_ERRORS = [
    ('misspelled property', ('', 'curent-speed = <9600>;', ''), {}),
    ('value outside the allowed range', ('', 'current-speed = <5000000>;', ''), {}),
    ('value not in the allowed list', ('', '', MMC % 'bus-width = <2>;'), {}),
    ('flag written with a value', ('', 'hw-flow-control = <1>;', ''), {}),
    ('required property missing', ('', '', SPI.replace('spi-max-frequency = <1000000>;', '') % ''), {}),
    ('number where a string list is expected', ('', 'status = <1>;', ''), {}),
    ('device needs a disabled node', ('', '', DMA % 'status = "disabled";' + DMAUSER.replace('kw,test-', 'acme,') % 'dmas = <&dma0 3 0>; dma-names = "rx-tx";'), {'more': NEEDS_DMA}),
    ('device on the wrong kind of bus', ('', '', 'p@50000000 { compatible = "kw,placeholder-pmic"; reg = <0x50000000 4>; };'), {}),
    ('address too large for the field', ('', '', I2C % 'p@2dd { compatible = "kw,placeholder-pmic"; reg = <0x2dd>; };'), {}),
    ('provider without the matching #...-cells', ('', '', DMAUSER % 'dmas = <&clkc 1>; dma-names = "rx-tx";'), {}),
    ('wrong number of specifier cells', ('', '', WDT % 'clocks = <&clkc>;'), {}),
    ('names list of the wrong length', ('', 'clock-names = "a", "b";', ''), {}),
    ('interrupt line used twice', ('', '', I2C.replace('interrupts = <3 2>', 'interrupts = <1 2>') % ''), {}),
    ('two devices with the same C name', ('', '', 'serial@40002000 { compatible = "kw,placeholder-uart"; reg = <0x40002000 0x1000>; interrupts = <2 2>; clocks = <&clkc 2>; };'
                                          ' x { compatible = "simple-bus"; #address-cells = <1>; #size-cells = <1>; ranges; serial@40002000 { compatible = "kw,placeholder-uart"; reg = <0x40002000 0x1000>; interrupts = <6 2>; clocks = <&clkc 2>; }; };'), {}),
    ('alias name with a bad character', ('aliases { UART0 = &uart0; };', '', ''), {}),
    ('alias written as a phandle', ('aliases { uart0 = <&uart0>; };', '', ''), {}),
    ('unknown /chosen property', ('chosen { kw,consol = &uart0; };', '', ''), {}),
    ('partitions overlap', ('', '', SPI % 'partition@0 { label = "a"; kw,index = <0>; reg = <0 0x2000>; }; partition@1000 { label = "b"; kw,index = <1>; reg = <0x1000 0x1000>; };'), {}),
    ('two partitions with one name', ('', '', SPI % 'partition@0 { label = "a"; kw,index = <0>; reg = <0 0x1000>; }; partition@1000 { label = "a"; kw,index = <1>; reg = <0x1000 0x1000>; };'), {}),
    ('non-empty ranges', ('', '', 'b { compatible = "simple-bus"; #address-cells = <1>; #size-cells = <1>; ranges = <0 0x50000000 0x1000>;'
                           ' serial@0 { compatible = "kw,placeholder-uart"; reg = <0 0x100>; interrupts = <2 2>; clocks = <&clkc 2>; }; };'), {}),
    ('interrupts-extended', ('', '', 'serial@40002000 { compatible = "kw,placeholder-uart"; reg = <0x40002000 0x1000>; interrupts-extended = <&ic 2 2>; };'), {}),
    ('enabled node without a binding', ('', '', 'x@40009000 { compatible = "acme,unknown"; reg = <0x40009000 0x100>; };'), {}),
    ('enabled node under a disabled bus', ('', '', I2C.replace('#size-cells = <0>;', '#size-cells = <0>; status = "disabled";')
                                           % 'p@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; status = "okay"; };'), {}),
    ('provider of the wrong class', ('', '', I2C % '#dma-cells = <2>;' + DMAUSER % 'dmas = <&i2c0 3 0>; dma-names = "rx-tx";'), {}),
    ('clock that is not a clock controller', ('', '', I2C % '#clock-cells = <1>;' + WDT % 'clocks = <&i2c0 1>;'), {}),
    ('register ranges overlap', ('', '', WDT.replace('0x40008000 0x1000', '0x40001800 0x1000').replace('w@40008000', 'w@40001800') % 'clocks = <&clkc 8>;'), {}),
    ('driver with a handler, node without interrupts', ('', '', I2C.replace('interrupts = <3 2>;', '') % ''), {}),
    ('interrupt priority out of range', ('', '', I2C.replace('interrupts = <3 2>', 'interrupts = <3 8>') % ''), {}),
    ('alias of an enabled node without a driver', ('aliases { osc0 = &osc; };', '', ''), {}),
    ('chosen device that is disabled', ('chosen { stdout-path = &w; };', '', 'w: ' + WDT % 'clocks = <&clkc 8>; status = "disabled";'), {}),
    ('built-in device needs a loadable driver', ('', '', DMA % '' + DMAUSER % 'dmas = <&dma0 3 0>; dma-names = "rx-tx";'), {'modules': ['pl080']}),
    ('unknown driver in --modules', ('', '', ''), {'modules': ['xuartt']}),
    ('partitions on a device without a unit', ('', '', WDT % 'clocks = <&clkc 8>; partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>; partition@0 { reg = <0 16>; }; };'), {}),
    # ---- exclusive groups, IPI, interrupt controller, facts ----
    # ---- 배타 그룹, IPI, 인터럽트 컨트롤러, 하드웨어 정보
    ('both eMMC hosts enabled', ('', '', MMC % '' + SDHCI % ''), {}),
    ('IPI more urgent than a device', ('', '', IPI % 'interrupts = <31 1>;'), {}),
    ('node labelled ipi without interrupts', ('', '', IPI % ''), {}),
    ('interrupt line the controller does not have', ('chosen { kw,irq-lines = <32>; };', '', I2C.replace('interrupts = <3 2>', 'interrupts = <40 2>') % ''), {}),
    ('device on the line of the IPI', ('', '', IPI % 'interrupts = <1 7>;'), {}),
    ('loader area larger than the code RAM', ('chosen { kw,code-ram = &code; kw,loader-ram-size = <0x40000>; };', '', ''), {}),
    ('memory region without a size', ('empty: rom@0 { reg = <0 0>; }; chosen { kw,rom = &empty; };', '', ''), {}),
    ('partition behind the end of the flash', ('', '', SPI % 'partition@ff000 { label = "a"; kw,index = <0>; reg = <0xff000 0x2000>; };'), {}),
    ('partition with a reserved label', ('', '', SPI % 'partition@0 { label = "ro"; kw,index = <0>; reg = <0 0x1000>; };'), {}),
    ('partition with the name of the other flag', ('', '', SPI % 'partition@0 { label = "guarded"; kw,index = <0>; reg = <0 0x1000>; };'), {}),
    ('kw,guarded with a value', ('', '', SPI % A.replace('reg =', 'kw,guarded = <1>; reg =')), {}),
    ('more areas closed for writing than a word has bits', ('', '', SPI % ' '.join(
        'partition@%x { label = "p%d"; kw,index = <%d>; reg = <0x%x 0x1000>; %s; };' % (i * 0x1000, i, i + 10, i * 0x1000, ('read-only', 'kw,guarded')[i % 2])
        for i in range(17))), {}),
    ('partition with the name of a boot area', ('', '', 'm: ' + CARD.replace('"fs"', '"m-boot1"').replace('reg = <0 0x1000>;', 'reg = <0 0x1000>; kw,guarded;')), {}),
    # ---- arrays and rows ----
    # ---- 배열과 행
    ('array property missing', ('', '', TAB % ''), {}),
    ('array element too large', ('', '', TAB % 'kw,weights = <1 65536>;'), {}),
    ('row missing, and no constant to tell an empty one', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; }; g@2 { reg = <2>; kw,bit = <1>; };'), {}),
    ('unknown property in a row', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; kw,divv = <2>; };'), {}),
    ('required property of a row missing', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; };'), {}),
    ('row disabled, and no constant to tell an empty one', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; status = "disabled"; }; g@1 { reg = <1>; kw,bit = <1>; };'), {}),
    ('two rows with one number', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; }; h@0 { reg = <0>; kw,bit = <1>; };'), {}),
    ('rows with and without a number', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; }; h { kw,bit = <1>; };'), {}),
    ('row number that is an address', ('', '', SPARSE % 'g@40000000 { reg = <0x40000000>; kw,bit = <1>; };'), {}),
    # ---- nodes and properties that nobody would read ----
    # ---- 읽는 곳이 없는 노드와 속성
    ('misspelled property of a fixed clock', ('', '', ''), {'swap': ('clock-frequency = <1000000>;', 'clock-frequency = <1000000>; clock-frequncy = <1>;')}),
    ('misspelled property of a bus', ('', '', ''), {'swap': ('ranges; interrupt-parent', 'ranges; rangess; interrupt-parent')}),
    ('misspelled property of a CPU', (CPUS % 'statsu = "disabled";', '', ''), {}),
    ('misspelled property of /cpus', ((CPUS % '').replace('#size-cells', 'status = "okay"; #size-cells'), '', ''), {}),
    ('unknown property beside the partitions', ('', '', (SPI % A).replace('partitions {', 'partitions { read-onli;')), {}),
    ('misspelled property of an eMMC card', ('', '', CARD.replace('reg = <0>; partitions', 'reg = <0>; statsu = "disabled"; partitions')), {}),
    ('unknown property of a disabled bus', ('', '', 'b { compatible = "simple-bus"; status = "disabled"; rangess; };'), {}),
    ("enabled node without 'compatible'", ('', '', WDT.replace('compatible = ', 'compatable = ') % 'clocks = <&clkc 8>;'), {}),
    ("enabled node without 'compatible' and without one that looks like it", ('', '', 'x: x { a; };'), {}),
    ("node without 'compatible' below a device that reads no rows", ('', 'x { a; };', ''), {}),
    ('memory node that /chosen does not name', ('m2: memory@30000000 { reg = <0x30000000 0x1000>; };', '', ''), {}),
    ('unknown property of the root node', ('', '', ''), {'swap': ('kw,placeholder;', 'kw,placeholdr;')}),
    ('placeholder hardware on a board that is none', ('', '', ''), {'swap': ('kw,placeholder;', '')}),
    ('labels that differ in case only', ('', '', 'UART0: serial@40002000 { compatible = "kw,placeholder-uart"; reg = <0x40002000 0x1000>; interrupts = <2 2>; clocks = <&clkc 2>; };'), {}),
    # ---- the interrupt controller of the CPU ----
    # ---- CPU의 인터럽트 컨트롤러
    ('cascaded interrupt controller', ('', '', GPIO + I2C.replace('interrupts = <3 2>', 'interrupt-parent = <&gpio>; interrupts = <0 2>') % ''), {}),
    ('unknown property of the interrupt controller', ('', '', ''), {'swap': ('priority-bits', 'priority-bit')}),
    ('number of priorities missing', ('', '', ''), {'swap': (BITS, '')}),
    ('number of priorities impossible', ('', '', ''), {'swap': (BITS, 'arm,num-irq-priority-bits = <2>;')}),
    ('number of priorities that ARMv6-M does not have', ('', '', ''), {'swap': ('"arm,v7m-nvic"', '"arm,v6m-nvic"')}),
    ('number of priorities missing, RISC-V', ('', '', ''), {'swap': (CTRL + '\n        interrupt-controller; #interrupt-cells = <2>; ' + BITS,
                                                                     'compatible = "riscv,plic0"; reg = <0xe000e100 0xc00>; interrupt-controller; #interrupt-cells = <2>;')}),
    ('interrupt controller without its marks', ('', '', ''), {'swap': ('interrupt-controller; #interrupt-cells = <2>;', '#interrupt-cells = <2>;')}),
    ('interrupt controller with three cells', ('', '', ''), {'swap': ('#interrupt-cells = <2>;', '#interrupt-cells = <3>;')}),
    ('two interrupt controllers of the CPU', ('', '', 'interrupt-controller@50000000 { compatible = "arm,v6m-nvic"; reg = <0x50000000 4>; interrupt-controller; #interrupt-cells = <2>; };'), {}),
    ('interrupt controller that is off', ('', '', ''), {'swap': (BITS, BITS + ' status = "disabled";')}),
    ('--irq-prio-default out of range', ('', '', ''), {'irq_prio_default': 8}),
    # ---- disabled nodes that something uses ----
    # ---- 다른 곳에서 사용하는 비활성 노드
    ('fixed clock that is disabled', ('', '', ''), {'swap': ('clock-frequency = <1000000>;', 'clock-frequency = <1000000>; status = "disabled";')}),
    ('memory region that is disabled', ('', '', ''), {'swap': ('code: memory@10000000 {', 'code: memory@10000000 { status = "disabled";')}),
    # ---- registers and lines, whoever uses them ----
    # ---- 사용 주체와 무관한 레지스터와 라인
    ('device on the registers of the IPI', ('', '', (IPI % 'interrupts = <31 7>;').replace('4000b000', '40001000')), {}),
    ('device on the interrupt controller', ('', '', WDT.replace('40008000', 'e000e100') % 'clocks = <&clkc 8>;'), {}),
    ('registers of the IPI inside the data RAM', (DATA, '', (IPI % 'interrupts = <31 7>;').replace('4000b000', '20000100')), {}),
    ('registers that overlap by one byte', ('', '', WDT.replace('0x40008000 0x1000', '0x40001fff 0x1000').replace('@40008000', '@40001fff') % 'clocks = <&clkc 8>;'), {}),
    ('registers that overlap by one byte at the end', ('', '', WDT.replace('0x40008000 0x1000', '0x40002000 0x1000').replace('@40008000', '@40002000') % 'clocks = <&clkc 8>;'),
     {'swap': ('reg = <0x40001000 0x1000>;', 'reg = <0x40001000 0x1001>;')}),
    ('registers that leave the address space', ('', '', WDT.replace('0x40008000 0x1000', '0xfffff000 0x1001').replace('@40008000', '@fffff000') % 'clocks = <&clkc 8>;'), {}),
    ('registers without a size', ('', '', WDT.replace('0x40008000 0x1000', '0x40008000 0') % 'clocks = <&clkc 8>;'), {}),
    ('second register block without a size', ('', '', IPI.replace('0x4000b000 0x1000', '0x4000b000 0x1000>, <0x4000c000 0') % 'interrupts = <31 7>;'), {}),
    ('two devices with one chip select', ('', '', (SPI % '')[:-2] + 'fl@0 { compatible = "jedec,spi-nor"; reg = <0>; spi-max-frequency = <1>; }; };'), {}),
    ('two devices with one I2C address', ('', '', I2C % 'a@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; }; b@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; };'), {}),
    ('first line that the controller does not have', ('chosen { kw,irq-lines = <32>; };', '', I2C.replace('interrupts = <3 2>', 'interrupts = <32 2>') % ''), {}),
    ('line that an ARMv7-M cannot have', ('', '', I2C.replace('interrupts = <3 2>', 'interrupts = <240 2>') % ''), {}),
    ('line that an ARMv6-M cannot have', ('', '', I2C.replace('interrupts = <3 2>', 'interrupts = <32 2>') % ''), {'swap': (V7, V6)}),
    ('more lines than an ARMv6-M has', ('chosen { kw,irq-lines = <33>; };', '', ''), {'swap': (V7, V6)}),
    ('line that the PLIC does not have', ('', '', I2C.replace('interrupts = <3 2>', 'interrupts = <8 2>') % ''), {'swap': (V7, PLIC)}),
    ('more lines than the PLIC has', ('chosen { kw,irq-lines = <9>; };', '', ''), {'swap': (V7, PLIC)}),
    ('PLIC without a line', ('', '', ''), {'swap': (V7, PLIC.replace('ndev = <7>', 'ndev = <0>'))}),
    ('loader area as large as the code RAM', ('chosen { kw,loader-ram-size = <0x20000>; };', '', ''), {}),
    ('memories that overlap by one byte', ((RAM % '').replace('30000000 0x1000', '1001ffff 0x1000').replace('@30000000', '@1001ffff'), '', ''), {}),
    ('partition that ends one unit behind the flash', ('', '', SPI % 'partition@0 { label = "a"; kw,index = <0>; reg = <0 0x100001>; };'), {}),
    ('partition one unit behind the end of a card of more than 4 GiB', ('', '', BIG % ('partitions', '1 0x1200')), {'more': SIZED}),
    ('both eMMC hosts enabled, their drivers loadable', ('', '', MMC % '' + SDHCI % ''), {'modules': ['dw_mshc', 'dwcmshc']}),
    # ---- aliases that name aliases ----
    # ---- 다른 별칭을 가리키는 별칭
    ('two aliases that name each other', ('aliases { a = "b"; b = "a"; };', '', ''), {}),
    ('alias that names itself, in /chosen', ('chosen { stdout-path = "zz"; }; aliases { zz = "zz"; };', '', ''), {}),
    # ---- classes and cells ----
    # ---- 클래스와 셀
    ('stdout-path that is no serial device', ('chosen { stdout-path = &w; };', '', 'w: ' + WDT % 'clocks = <&clkc 8>;'), {}),
    ('system timer that is no timer', ('chosen { kw,system-timer = &uart0; };', '', ''), {}),
    ('system timer that a suspend stops', ('chosen { kw,system-timer = &t; };', '', TIMER % ''), {}),
    # ---- clocks that nobody takes, DMA channels, memories ----
    # ---- 사용하지 않는 클록, DMA 채널, 메모리
    ('clock name that no field uses', ('', '', HOST % 'clocks = <&clkc 5>, <&clkc 6>; clock-names = "bus", "cores";'), {'more': NAMED}),
    ('clock names of another host', ('', '', HOST % 'clocks = <&clkc 5>, <&clkc 6>, <&osc>; clock-names = "bus", "biu", "ciu";'), {'more': NAMED}),
    ('name for a clock behind the one that a field takes', ('', 'clock-names = "a", "b";', ''), {'swap': ('clocks = <&clkc 1>;', 'clocks = <&clkc 1>, <&clkc 2>;')}),
    ('clock name in a row', ('', '', SPARSE % 'g@0 { reg = <0>; kw,bit = <1>; clocks = <&clkc 1>, <&clkc 2>; clock-names = "in", "out"; };'), {}),
    ('two users of one DMA channel', ('', 'dmas = <&dma0 3 1>;', DMA % '' + MMC % 'dmas = <&dma0 3 0>; dma-names = "rx-tx";'), {}),
    ('one of two DMA channels that belong together', ('', '', DMA % '' + SPI_DMA % 'dmas = <&dma0 3 1>; dma-names = "tx";'), {}),
    ('DMA channels without names', ('', '', DMA % '' + SPI_DMA % 'dmas = <&dma0 3 1>, <&dma0 2 1>;'), {}),
    ('DMA channel with a name that nobody knows', ('', '', DMA % '' + SPI_DMA % 'dmas = <&dma0 3 1>, <&dma0 2 1>; dma-names = "rx", "txx";'), {}),
    ('DMA channels of two controllers', ('', '', DMA % '' + DMA2 % '' + SPI_DMA % 'dmas = <&dma0 3 1>, <&dma1 2 1>; dma-names = "rx", "tx";'), {}),
    ('device that needs free transfers behind a controller for memory commands', ('', '', QSPI % 'f@0 { compatible = "acme,nor"; reg = <0>; };'), {'more': {'flash/acme_nor': NOR2}}),
    ('DMA channels of the other kind of SPI controller', ('', '', DMA % '' + QSPI % 'dmas = <&dma0 3 1>, <&dma0 2 1>; dma-names = "rx", "tx";'), {}),
    ('DMA for the header of a command', ('', '', SPI_DMA % 'kw,dma-min = <15>;'), {}),
    ('one user that names a DMA channel twice', ('', 'dmas = <&dma0 3 1>, <&dma0 3 2>;', DMA % ''), {}),
    ('device inside the data RAM', (DATA, '', WDT.replace('40008000 0x1000', '20007000 0x1000').replace('@40008000', '@20007000') % 'clocks = <&clkc 8>;'), {}),
    ('device that begins below the shared RAM', (DATA.replace('data-ram', 'shared-ram'), '', WDT.replace('40008000 0x1000', '1ffff000 0x1004').replace('@40008000', '@1ffff000') % 'clocks = <&clkc 8>;'), {}),
    ('second register block inside the code RAM', ('', '', WDT.replace('0x40008000 0x1000', '0x40008000 0x1000>, <0x1001ff00 0x100') % 'clocks = <&clkc 8>;'), {}),
    ('provider with another number of cells than its binding says', ('', '', (DMA % '').replace('#dma-cells = <2>', '#dma-cells = <1>')), {}),
    # ---- memory nodes and the system heap ----
    # ---- 메모리 노드와 시스템 힙
    ('unknown property of a memory', (RAM % 'kw,no-dna;', '', ''), {}),
    ('property of a memory that nobody reads', (RAM % 'label = "x";', '', ''), {}),
    ('misspelled standard property of the data RAM', (DATA.replace('0x8000>;', '0x8000>; statsu = "disabled";'), '', ''), {}),
    ('unknown property of the data RAM', (DATA.replace('0x8000>;', '0x8000>; kw,hepa = "off";'), '', ''), {}),
    ('memory in or out of the heap', (RAM % 'kw,heap = "yes";', '', ''), {}),
    ('memory of a core that does not exist', (RAM % 'kw,one-core = <7>;' + ' cpus { #address-cells = <1>; #size-cells = <0>; cpu@0 { compatible = "arm,cortex-m3"; reg = <0>; }; };', '', ''), {}),
    ('kept-out part without a size', (RAM % 'kw,heap-keep-out = <0x100>;', '', ''), {}),
    ('kept-out parts overlap', (RAM % 'kw,heap-keep-out = <0x200 0x100 0x100 0x101>;', '', ''), {}),
    ('kept-out part behind the end of the memory', (RAM % 'kw,heap-keep-out = <0xff0 0x20>;', '', ''), {}),
    ('memory in two parts', ((RAM % '').replace('0x1000>', '0x1000 0x30002000 0x1000>'), '', ''), {}),
    ('memories overlap, one is not in /chosen', ((RAM % '').replace('30000000', '1001ff00'), '', ''), {}),
    ('device inside a memory that /chosen does not name', ((RAM % '').replace('30000000', '40008000'), '', WDT % 'clocks = <&clkc 8>;'), {}),
    # ---- partition numbers ----
    # ---- 파티션 번호
    ('partition without a number', ('', '', SPI % 'partition@0 { label = "fs"; reg = <0 0x1000>; };'), {}),
    ('partition number too large', ('', '', SPI % 'partition@0 { label = "fs"; kw,index = <255>; reg = <0 0x1000>; };'), {}),
    ('two partitions with one number', ('', '', SPI % (A + ' partition@1000 { label = "log"; kw,index = <7>; reg = <0x1000 0x1000>; };')), {}),
    ('one number on two storage devices', ('', '', SPI % A + CARD), {}),
    ('boot slots on two devices', ('', '', SPI % A.replace('<7>', '<4>') + CARD.replace('<7>', '<1>')), {}),
    ('unknown property of a partition', ('', '', SPI % A.replace('kw,index', 'kw,indx')), {}),
    ('partition label that is no name', ('', '', SPI % A.replace('"a"', '"a*/"')), {}),
    ('partitions below something that is no storage device', ('', '', 'x { compatible = "simple-bus"; partitions { compatible = "fixed-partitions"; }; };'), {}),
    ('partition node with another name', ('', '', (SPI % A).replace('partitions {', 'parts {')), {}),
    ('partitions on a device with a loadable driver', ('', '', CARD), {'modules': ['dw_mshc']}),
    # ---- the chip select of a flash ----
    # ---- 플래시의 칩 선택
    ('flash with a chip select that its controller does not have', ('', '', SPI_DMA % ('num-cs = <2>;' + FLASH % (2, 2, 2, ''))), {}),
    ('flash with a chip select above 0 without num-cs', ('', '', SPI_DMA % (FLASH % (1, 1, 1, ''))), {}),
    ('disabled flash with a chip select above 7', ('', '', 'p: spi@4000e000 { compatible = "acme,spi"; reg = <0x4000e000 0x100>; #address-cells = <1>; #size-cells = <0>; %s };' % (FLASH % (8, 8, 8, OFF))), {'more': PINS}),
    ('disabled flash without a chip select', ('', '', SPI_DMA % 'flash { compatible = "jedec,spi-nor"; status = "disabled"; };'), {}),
    ('flash with two chip selects', ('', '', SPI_DMA % ('num-cs = <2>;' + (FLASH % (0, 0, 0, '')).replace('reg = <0>', 'reg = <0>, <1>'))), {}),
    ('disabled flash with two chip selects', ('', '', SPI_DMA % ('num-cs = <2>;' + (FLASH % (0, 0, 0, OFF)).replace('reg = <0>', 'reg = <0>, <1>'))), {}),
    ('disabled flash and another device on one chip select', ('', '', SPI_DMA % ('num-cs = <2>;' + FLASH % (1, 1, 1, OFF) + SENSE % (1, 1, 1))), {'more': SENSOR}),
    ('flash on an SPI bus with a loadable driver', ('', '', SPI_DMA % (FLASH % (0, 0, 0, ''))), {'modules': ['spi_nor']}),
    ('flash behind an SPI controller with a loadable driver', ('', '', SPI_DMA % (FLASH % (0, 0, 0, ''))), {'modules': ['xspi', 'spi_nor']}),
    ('disabled flash behind an SPI controller with a loadable driver', ('', '', SPI_DMA % (FLASH % (0, 0, 0, OFF))), {'modules': ['xspi']}),
    ('eMMC host with a loadable driver', ('', '', MMC % ''), {'modules': ['dw_mshc']}),
    ('eMMC host whose driver comes with a module only', ('', '', 'late { compatible = "kw,sim-mmcmod"; };'), {'more': LATE, 'modules': ['mmcmod']}),
    ('something else than an eMMC behind an eMMC host', ('', '', MMC % 'wifi { compatible = "acme,wifi"; };'), {'more': WIFI}),
    ('device in the registers of a disabled eMMC host', ('', '', MMC % '' + SDHCI % OFF + UART3), {}),
    ('device in the registers of a disabled SPI controller with a flash', ('', '', DMA % '' + SPI_DMA % (OFF + FLASH % (0, 0, 0, '')) + UART3.replace('40006800', '4000e080')), {}),
    ('device in the registers of a disabled DMA controller', ('', '', DMA % '' + DMA2 % OFF + MMC % '' + UART3.replace('40006800', '4000d800')), {}),
    ('DMA controller with a loadable driver beside an eMMC host', ('', '', DMA % '' + MMC % ''), {'modules': ['pl080']}),
    ('DMA controller with a loadable driver beside a disabled flash', ('', '', DMA % '' + SPI_DMA % (FLASH % (0, 0, 0, OFF))), {'modules': ['pl080']}),
    ('disabled eMMC host in the data RAM', (DATA, '', DMA % '' + SPI_DMA % (FLASH % (0, 0, 0, '')) + (SDHCI % OFF).replace('40006000', '20007000')), {}),
    ('flash by DMA through a data register that the binding does not name', ('', '', DMA % '' + 'p: spi@4000d000 { compatible = "acme,spi"; reg = <0x4000d000 0x100>; dmas = <&dma0 1 1>; dma-names = "rx-tx"; #address-cells = <1>; #size-cells = <0>; %s };' % (FLASH % (0, 0, 0, ''))), {'more': PINS_DMA}),
    ('flash by DMA through a data register behind the register block', ('', '', DMA % '' + (SPI_DMA % ('dmas = <&dma0 2 4>, <&dma0 3 5>; dma-names = "rx", "tx"; ' + FLASH % (0, 0, 0, ''))).replace('0x4000e000 0x100', '0x4000e000 0x8')), {}),
    ('flash on a bus with chip selects on pins', ('', '', 'p: spi@4000e000 { compatible = "acme,spi"; reg = <0x4000e000 0x100>; cs-gpios = <1>; #address-cells = <1>; #size-cells = <0>; %s };' % (FLASH % (0, 0, 0, OFF))), {'more': PINS}),
    # ---- entries, numbers and addresses that are missing or do not fit ----
    # ---- 누락됐거나 맞지 않는 항목, 번호, 주소
    ('compatible in upper case', ('', '', WDT.replace('kw,placeholder-wdt', 'ACME,wdt') % ''), {}),
    ("'clocks' missing", ('', '', WDT % ''), {}),
    ('clock number with two cells', ('', '', I2C % '#clock-cells = <2>;' + WDT % 'clocks = <&i2c0 1 2>;'), {'more': {'clock/acme_clk': CLK2}, 'swap': ('kw,placeholder-i2c', 'acme,clk2')}),
    ("'reg' missing", ('', '', 'w { compatible = "kw,placeholder-wdt"; clocks = <&clkc 8>; };'), {}),
    ('fixed clock without a rate', ('', '', ''), {'swap': ('clock-frequency = <1000000>;', '')}),
    ('fixed clock with rate 0', ('', '', ''), {'swap': ('clock-frequency = <1000000>;', 'clock-frequency = <0>;')}),
    ('bus without ranges above a memory-mapped device', ('', '', 'b { compatible = "simple-bus"; #address-cells = <1>; #size-cells = <1>; ' + WDT % 'clocks = <&clkc 8>;' + ' };'), {}),
    ('address above 32 bits', ('', '', 'b { compatible = "simple-bus"; ranges; #address-cells = <2>; #size-cells = <1>; w@100000000 { compatible = "kw,placeholder-wdt"; reg = <1 0 1>; clocks = <&clkc 8>; }; };'), {}),
    ('one name for two clocks', ('', '', (MMC % '').replace('"biu", "ciu"', '"biu", "biu"')), {}),
    ('devices that need each other', ('', '', 'clk2: c@40010000 { compatible = "kw,placeholder-clkc"; reg = <0x40010000 0x1000>; #clock-cells = <1>; clocks = <&clkc 1>; };'), {'swap': ('clocks = <&osc>', 'clocks = <&clk2 1>')}),
    ('255 devices', ('', '', ''.join('d%d { compatible = "kw,test-table"; kw,weights = <>; };' % i for i in range(253))), {}),
    ('256 dependencies', ('', '', ''.join('t%d: d%d { compatible = "kw,test-table"; kw,weights = <>; g { kw,bit = <1>; kw,source = <&uart0>; }; };' % (i, i) for i in range(200))
                          + ''.join('v%d { compatible = "acme,two"; a = <&uart0>; b = <&t%d>; };' % (i, i) for i in range(28))),
     {'more': {'none/two': {"compatible": "acme,two", "driver": "two", "fields": [{"name": "a", "type": "dev", "phandle": "a", "class": "serial"}, {"name": "b", "type": "dev", "phandle": "b", "class": "none"}]}}}),
    ('alias too long for a name in /dev', ('aliases { abcdefghijklmnop = &uart0; };', '', ''), {}),
    ('/chosen with a path that does not exist', ('chosen { stdout-path = "/soc/uart"; };', '', ''), {}),
    ('/chosen with a number 0', ('chosen { kw,irq-lines = <0>; };', '', ''), {}),
    ('memory regions overlap', ('rom: rom@10010000 { reg = <0x10010000 0x20000>; }; chosen { kw,rom = &rom; };', '', ''), {}),
    ('flash size with three cells', ('', '', SPI.replace('size = <0x100000>', 'size = <0 0 1>') % A), {'more': {'flash/acme_nor': NOR2}, 'swap': ('jedec,spi-nor', 'acme,nor')}),
    ('flash size with three cells, read by the driver', ('', '', SPI.replace('size = <0x100000>', 'size = <0 0 1>') % A), {}),
    ('partition without reg', ('', '', SPI % 'p { label = "a"; };'), {}),
    ('partition that is no multiple of a block', ('', '', CARD.replace('reg = <0 0x1000>', 'reg = <0 0x1001>')), {}),
    ('partition above 32 bits of blocks', ('', '', CARD.replace('partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>;', 'partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <2>;').replace('reg = <0 0x1000>', 'reg = <0 0x200 0>')), {}),
    # ---- interrupts ----
    # ---- 인터럽트
    ("'interrupts' without a controller above", ('x { compatible = "kw,test-any"; interrupts = <1>; };', '', ''), {}),
    ('interrupt parent that is no controller', ('', '', 'x { compatible = "kw,test-any"; interrupts = <5 1>; interrupt-parent = <&clkc>; };'), {}),
    ('number of interrupt cells', ('', '', 'x { compatible = "kw,test-any"; interrupts = <5 1 6>; };'), {}),
    ('clock entry without a reference', ('', '', WDT % 'clocks = <8>;'), {}),
    # ---- fields that only a few drivers have ----
    # ---- 일부 드라이버에만 있는 필드
    ('address block missing', ('', '', 'x@50000000 { compatible = "acme,odd"; reg = <0x50000000 4>; };'), {'more': ODD}),
    ('reference missing', ('', '', 'x@50000000 { compatible = "acme,odd"; reg = <0x50000000 4>, <0x50001000 4>; };'), {'more': ODD}),
    ('entry of a list missing', ('', '', 'x@50000000 { compatible = "acme,odd"; reg = <0x50000000 4>, <0x50001000 4>; acme,ref = <&uart0>; };'), {'more': ODD}),
    ('cell that the provider does not give', ('', '', 'x@50000000 { compatible = "acme,odd"; reg = <0x50000000 4>, <0x50001000 4>; acme,ref = <&uart0>; clocks = <&clkc 1>; };'), {'more': ODD}),
    ('word missing', ('', '', 'x { compatible = "acme,mode"; };'), {'more': MODE}),
    ('word that is not in the list', ('', '', 'x { compatible = "acme,mode"; acme,mode = "slwo"; };'), {'more': MODE}),
    ('reference written as a list', ('', '', TAB % 'kw,weights = <1>; g@0 { reg = <0>; kw,bit = <1>; kw,source = <&uart0 1>; };'), {}),
    ('two cells where one belongs', ('', 'current-speed = <1 2>;', ''), {}),
    ('string where a number belongs', ('', 'current-speed = "fast";', ''), {}),
    ('reference where a number belongs', ('', 'current-speed = <&clkc>;', ''), {}),
    ('two strings where one belongs', ('', 'status = "okay", "x";', ''), {}),
]


# Mistakes in binding files: (what is wrong, <class>/<driver> of the file, content).
# 바인딩 파일 오류는 (잘못된 점, 파일의 <클래스>/<드라이버>, 내용) 순이다.
def _b(**changes):
    b = {"compatible": "acme,thing", "driver": "thing", "class": "serial", "sources": [],
         "fields": [{"name": "res", "type": "res"}, {"name": "n", "type": "u8", "prop": "acme,n", "default": 1}]}
    b.update(changes)
    return b


def _u8(**more):
    return _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", **more}])


BAD_BINDINGS = [
    ('one compatible listed twice', 'serial/thing', _b(compatible=["acme,thing", "acme,thing"])),
    ('field called like a word of C', 'serial/thing', _b(fields=[{"name": "default", "type": "u8", "prop": "acme,n"}])),
    ('member of a row called like a word of C', 'serial/thing', _b(fields=[{"name": "t", "type": "children", "fields": [{"name": "int", "type": "u8", "prop": "acme,n"}]}])),
    ('string twice in a map', 'serial/thing', _u8(map=[["a", "A"], ["b", "B"], ["a", "C"]])),
    ('property twice in bits', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "bits": [["p", "A"], ["p", "B"]]}])),
    ('max outside the type', 'serial/thing', _u8(max=256)),
    ('min outside the type', 'serial/thing', _u8(min=-1)),
    ('enum outside the type', 'serial/thing', _u8(enum=[1, 999])),
    ('min above max', 'serial/thing', _u8(min=5, max=4)),
    ('const outside the type', 'serial/thing', _b(fields=[{"name": "n", "type": "i8", "const": 128}])),
    ('default above max', 'serial/thing', _u8(default=5, max=4)),
    ('default below min', 'serial/thing', _u8(default=3, min=4)),
    ('default that is not in enum', 'serial/thing', _u8(default=3, enum=[1, 2])),
    ('value of a compatible outside the type', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "by-compatible": {"acme,thing": 256}}])),
    ('unknown key', 'serial/thing', _b(sorces=["thing.c"])),
    ('unknown key in a field', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "defualt": 1}])),
    ('unknown class', 'serial/thing', _b(**{"class": "serail"})),
    ('class differs from the directory', 'timer/thing', _b()),
    ('file is not called like the driver', 'serial/thingy', _b()),
    ('hardware without a driver in a class directory', 'serial/thing', {"compatible": "acme,thing", "driver": None}),
    ('unknown field type', 'serial/thing', _b(fields=[{"name": "n", "type": "u64", "prop": "acme,n"}])),
    ('field without a source', 'serial/thing', _b(fields=[{"name": "n", "type": "u8"}])),
    ('field listed twice', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "const": 1}, {"name": "n", "type": "u8", "const": 2}])),
    ('device reference without a class', 'serial/thing', _b(fields=[{"name": "bus", "type": "dev", "parent": True}])),
    ('source file that does not exist', 'serial/thing', _b(sources=["serial/thing.c"])),
    ('data without a header', 'serial/thing', _b(data="struct thing_data")),
    ('driver name that is not an identifier', 'serial/thing', _b(driver="Thing-1")),
    ('driver that already has a binding', 'serial/xuart', _b(driver="xuart")),
    ('compatible that already has a binding', 'serial/thing', _b(compatible="kw,placeholder-uart")),
    ('too many flag bits for the width', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "width": "u8",
                                                                   "bits": [["p%d" % i, "B%d" % i] for i in range(9)]}])),
    ('count of something that is no table', 'serial/thing', _b(fields=[{"name": "n", "type": "count", "of": "m"}])),
    ('resource inside a row', 'serial/thing', _b(fields=[{"name": "t", "type": "children", "fields": [{"name": "r", "type": "res"}]}])),
    ('table with a reserved name', 'serial/thing', _b(fields=[{"name": "data", "type": "u8-array", "prop": "acme,d"}])),
    ('bad name of an exclusive group', 'serial/thing', _b(exclusive="Emmc Host")),
    ('not JSON', 'serial/thing', '{ "compatible": '),
    ('not a JSON object', 'serial/thing', '["acme,thing"]'),
    ('key written twice', 'serial/thing', '{"compatible": "acme,thing", "driver": "thing", "driver": "thing2"}'),
    ('value for a compatible missing', 'serial/thing', _b(compatible=["acme,thing", "acme,thing2"], fields=[{"name": "n", "type": "u8", "by-compatible": {"acme,thing": 1}}])),
    ('value for an unknown compatible', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "by-compatible": {"acme,thing": 1, "acme,think": 2}}])),
    ('unknown class in a field', 'serial/thing', _b(fields=[{"name": "bus", "type": "dev", "parent": True, "class": "spy"}])),
    ('property name that cannot be one', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme n"}])),
    ('register block without a name', 'serial/thing', _b(fields=[{"name": "a", "type": "addr"}])),
    ('binding without a compatible', 'serial/thing', {"driver": "thing"}),
    ('absolute path of a source', 'serial/thing', _b(sources=["/thing.c"])),
    ('data-words out of range', 'serial/thing', _b(**{"data-words": 5000})),
    ('two constants with one name', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "bits": [["a", "X"], ["b", "X"]]}])),
    ('flags of an odd width', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "width": "u9", "bits": [["a", "X"]]}])),
    ('constant in lower case', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "bits": [["a", "x"]]}])),
    ('part that is not size', 'serial/thing', _b(fields=[{"name": "n", "type": "u32", "reg": 0, "part": "end"}])),
    ('number from a list without its cell', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "phandles": "dmas"}])),
    ('map without a property', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "const": 1, "map": [["x", "X"]]}])),
    ('constant of a map in lower case', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "map": [["x", "x"]]}])),
    ('array without a property', 'serial/thing', _b(fields=[{"name": "n", "type": "u8-array"}])),
    ('table without members', 'serial/thing', _b(fields=[{"name": "n", "type": "children"}])),
    ('clock without an entry', 'serial/thing', _b(fields=[{"name": "n", "type": "clk"}])),
    ('device without a source', 'serial/thing', _b(fields=[{"name": "n", "type": "dev", "class": "dma"}])),
    ('binding file outside of a class directory', 'thing', _b()),
    ('binding that is not UTF-8', 'serial/thing', b'{"doc": "\xff"}'),
    # ---- values of the wrong JSON type ----
    # ---- JSON 타입이 잘못된 값
    ('sources that is no list', 'serial/thing', _b(sources="serial/thing.c")),
    ('compatible that is no string', 'serial/thing', _b(compatible=[1])),
    ('compatible without an entry', 'serial/thing', _b(compatible=[])),
    ('driver that is a number', 'serial/thing', _b(driver=5)),
    ('isr that is a string', 'serial/thing', _b(isr="true")),
    ('data-words that is a string', 'serial/thing', _b(**{"data-words": "4"})),
    ('data-words that is true', 'serial/thing', _b(**{"data-words": True})),
    ('partition-unit that is 0', 'serial/thing', _b(**{"partition-unit": 0})),
    ('cells that is a number', 'serial/thing', _b(cells=2)),
    ('fields that is an object', 'serial/thing', _b(fields={"name": "n"})),
    ('field that is a string', 'serial/thing', _b(fields=["n"])),
    ('field name that is a number', 'serial/thing', _b(fields=[{"name": 1, "type": "u8", "const": 1}])),
    ('field type that is a list', 'serial/thing', _b(fields=[{"name": "n", "type": ["u8"], "const": 1}])),
    ('const that is a string', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "const": "1"}])),
    ('enum that is a number', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "enum": 1}])),
    ('bits that is no list of pairs', 'serial/thing', _b(fields=[{"name": "flags", "type": "flags", "bits": ["acme,x"]}])),
    ('map with a number', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "map": [["x", 1]]}])),
    ('default that is no string of the map', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "map": [["x", "X"]], "default": 0}])),
    ('parent that is false', 'serial/thing', _b(fields=[{"name": "bus", "type": "dev", "parent": False, "class": "spi"}])),
    ('cell that is negative', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "phandles": "dmas", "cell": -1}])),
    ('SPI controller that does not know the chip selects of flash chips', 'spi/thing', _b(**{"class": "spi", "bus": "spi"})),
    ('SPI controller with two masks of chip selects', 'spi/thing', _b(**{"class": "spi", "bus": "spi", "fields": [{"name": "a", "type": "flash-cs"}, {"name": "b", "type": "flash-cs"}]})),
    ('data register of a DMA entry that no field takes', 'spi/thing', _b(**{"class": "spi", "bus": "spi", "dma-data": {"tx": 8}, "fields": [{"name": "a", "type": "flash-cs"}]})),
    ('data register of a DMA entry whose name says no direction', 'spi/thing', _b(**{"class": "spi", "bus": "spi", "dma-data": {"both": 8}, "fields": [
        {"name": "a", "type": "flash-cs"}, {"name": "d", "type": "dev", "phandles": "dmas", "entry": "both", "class": "dma"}]})),
    ('data register at an odd offset', 'spi/thing', _b(**{"class": "spi", "bus": "spi", "dma-data": {"tx": 9}, "fields": [
        {"name": "a", "type": "flash-cs"}, {"name": "d", "type": "dev", "phandles": "dmas", "entry": "tx", "class": "dma"}]})),
    ('data register of something else', 'serial/thing', _b(**{"dma-data": {"tx": 8}, "fields": [{"name": "d", "type": "dev", "phandles": "dmas", "entry": "tx", "class": "dma"}]})),
    ('mask of chip selects of something else', 'serial/thing', _b(fields=[{"name": "a", "type": "flash-cs"}])),
    ('mask of chip selects with a property', 'spi/thing', _b(**{"class": "spi", "bus": "spi", "fields": [{"name": "a", "type": "flash-cs", "prop": "x"}]})),
    ('mask of chip selects in a table', 'serial/thing', _b(fields=[{"name": "t", "type": "children", "fields": [{"name": "a", "type": "flash-cs"}]}])),
    ('text that would end a comment', 'serial/thing', _b(fields=[{"name": "n", "type": "u8", "prop": "acme,n", "map": [["*/", "X"]]}])),
]


# Mistakes in classes.json: (what is wrong, content; None: no file).
# classes.json의 오류는 (잘못된 점, 내용) 순이다. None이면 파일이 없다.
BAD_CLASSES = [
    ('no classes.json', None),
    ('classes that are no object', []),
    ('class name', {"none": {"id": 0}, "Serial": {"id": 1}}),
    ('class that is no object', {"none": 0}),
    ('unknown key of a class', {"none": {"id": 0}, "a": {"id": 1, "sorces": []}}),
    ('class without an id', {"none": {"id": 0}, "a": {}}),
    ('id 0 for another class', {"none": {"id": 0}, "a": {"id": 0}}),
    ('id of the wrong type', {"none": {"id": 0}, "a": {"id": "1"}}),
    ('two classes with one id', {"none": {"id": 0}, "a": {"id": 1, "mandatory-ops": 1}, "b": {"id": 1, "mandatory-ops": 1}}),
    ('number of operations', {"none": {"id": 0}, "a": {"id": 1, "mandatory-ops": 256}}),
    ('more operations than a waiting device refuses', {"none": {"id": 0}, "a": {"id": 1, "mandatory-ops": 17}}),
    ('class without operations', {"none": {"id": 0}, "a": {"id": 1}}),
    ('operations for class none', {"none": {"id": 0, "mandatory-ops": 1}}),
    ('class none missing', {"a": {"id": 1, "mandatory-ops": 1}}),
    ('class core that does not exist', {"none": {"id": 0}, "a": {"id": 1, "mandatory-ops": 1, "sources": ["a/a_core.c"]}}),
]


def bad_classes_message(content):
    d = tempfile.mkdtemp()
    try:
        if content is not None:
            with open(os.path.join(d, 'classes.json'), 'w', encoding='utf-8') as f:
                json.dump(content, f)
        load_classes([d], ROOT)
    except DtError as e:
        return str(e).replace(d + os.sep, '').replace(d, '<dir>')
    finally:
        shutil.rmtree(d)
    return None


def generate(parts, swap=None, bindings=BINDINGS, **kw):
    text = BOARD % parts
    if swap:
        if text.count(swap[0]) != 1:
            raise AssertionError('%d times in the board: %s' % (text.count(swap[0]), swap[0]))
        text = text.replace(*swap)
    gen = Generator(parse_text(HEAD + text, 't.dts'), bindings, CLASSES, **kw).run()
    return gen, emit(gen, 't.dts')


def extra_clocks(count):
    nodes = []
    for n in range(count):
        reg = 0x40002000 + 4096 * n
        nodes.append(f'clk{n}: clock-controller@{reg:x} {{ compatible = "kw,placeholder-clkc"; '
                     f'reg = <0x{reg:x} 0x1000>; #clock-cells = <1>; clocks = <&osc>; }};')
    return ''.join(nodes)


def board_message(parts, more=None, **kw):
    if more:
        r = with_bindings(more, lambda roots: generate(parts, bindings=load_bindings(roots, CLASSES), **kw))
        return r if isinstance(r, str) else None
    try:
        generate(parts, **kw)
    except DtError as e:
        return str(e)
    return None


def with_bindings(files, fn):
    """Call fn(binding roots) with extra binding files {'<class>/<driver>': content}."""
    d = tempfile.mkdtemp()
    try:
        for name, content in files.items():
            os.makedirs(os.path.join(d, os.path.dirname(name)), exist_ok=True)
            with open(os.path.join(d, name + '.json'), 'wb') as f:
                f.write(content if isinstance(content, bytes) else content.encode() if isinstance(content, str) else json.dumps(content).encode())
        return fn(ROOTS + [d])
    except DtError as e:
        return str(e).replace(d + os.sep, '').replace(ROOT + os.sep, '')
    finally:
        shutil.rmtree(d)


def bad_binding_message(name, content):
    r = with_bindings({name: content}, lambda roots: load_bindings(roots, CLASSES, ROOT))
    return r if isinstance(r, str) else None


def listing():
    return ('\n'.join('%s | %s' % (what, board_message(parts, **kw)) for what, parts, kw in BOARD_ERRORS),
            '\n'.join(['%s | %s' % (what, bad_binding_message(n, c)) for what, n, c in BAD_BINDINGS]
                      + ['%s | %s' % (what, bad_classes_message(c)) for what, c in BAD_CLASSES]))


class Errors(unittest.TestCase):
    def test_every_case_is_an_error(self):
        for what, parts, kw in BOARD_ERRORS:
            msg = board_message(parts, **kw)
            self.assertIsNotNone(msg, 'accepted: ' + what)
            self.assertRegex(msg, r'^(t\.dts:\d+: )?error: ', what)
        for what, name, content in BAD_BINDINGS:
            msg = bad_binding_message(name, content)
            self.assertIsNotNone(msg, 'accepted: ' + what)
            self.assertRegex(msg, r'(^|: )error: ', what)
        for what, content in BAD_CLASSES:
            self.assertIsNotNone(bad_classes_message(content), 'accepted: ' + what)
        with self.assertRaisesRegex(DtError, 'binding directory /nonexistent does not exist'):
            load_classes(['/nonexistent'])

    def test_messages_are_the_pinned_ones(self):
        with open(os.path.join(HERE, 'kwdt_messages.txt'), encoding='utf-8') as f:
            pinned = f.read().split('\n\n')
        board, binding = listing()
        self.maxDiff = None
        self.assertEqual(board, pinned[1].strip())
        self.assertEqual(binding, pinned[2].strip())

    def test_dependency_loop(self):
        gen = Generator(parse_text(HEAD + BOARD % ('', '', ''), 't.dts'), BINDINGS, CLASSES)
        gen.validate(); gen.find_controller(); gen.select(); gen.evaluate()
        a, b = gen.devices[0], gen.devices[1]
        a.deps.append(b)                       # clkc -> uart0 -> clkc
                                               # clkc에서 uart0을 거쳐 다시 clkc로 이어진다.
        with self.assertRaises(DtError) as e:
            gen.order()
        self.assertIn('loop', str(e.exception))


class Boards(unittest.TestCase):
    def test_child_of_a_disabled_bus_is_left_out(self):
        text = I2C.replace('#size-cells = <0>;', '#size-cells = <0>; status = "disabled";') \
            % 'p@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; };'
        gen, _ = generate(('', '', text))
        self.assertEqual([d.ident for d in gen.devices], ['clkc', 'uart0'])
        self.assertEqual([why for node, why in gen.skipped],
                         ['status = "disabled"', 'parent /soc/i2c@40003000 has status = "disabled"'])

    def test_valid_boards_are_accepted(self):
        self.assertIsNone(board_message(('', '', '')))
        self.assertIsNone(board_message(('', '', I2C % '')))
        self.assertIsNone(board_message(('', '', SPI % 'partition@0 { label = "a"; kw,index = <0>; reg = <0 0x100000>; };')))   # fills the chip
            # 칩 전체를 채운다.
        self.assertIsNone(board_message(('', '', MMC % '' + SDHCI % 'status = "disabled";')))
        self.assertIsNone(board_message(('', '', IPI % 'interrupts = <31 2>;')))                                # equal is allowed
            # 같아도 된다.
        # two clock controllers on one board are fine: a clock reference names its controller
        # 클록 참조가 컨트롤러를 지정하므로 보드 하나에 클록 컨트롤러가 두 개 있어도 된다.
        two = ('clk2: clock-controller@40010000 { compatible = "kw,placeholder-clkc"; reg = <0x40010000 0x1000>;'
               ' #clock-cells = <1>; clocks = <&osc>; };' + WDT % 'clocks = <&clk2 1>;')
        self.assertIn('.clk = { &kw_dev_clk2, 1u }', generate(('', '', two))[1]['devicetree_generated.c'])

    def test_limits_that_are_accepted(self):
        """The last value on the right side of each limit; BOARD_ERRORS has the first one on the wrong side."""
        at = lambda place, size: WDT.replace('40008000 0x1000', '%x 0x%x' % (place, size)).replace('@40008000', '@%x' % place) % 'clocks = <&clkc 8>;'
        line = lambda n: I2C.replace('interrupts = <3 2>', 'interrupts = <%d 2>' % n) % ''
        two = 'a@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; }; b@2e { compatible = "kw,placeholder-pmic"; reg = <0x2e>; };'
        for what, parts, kw in (
                ('registers side by side', ('', '', at(0x40002000, 0x1000)), {}),
                ('registers up to the end of the address space', ('', '', at(0xfffff000, 0x1000)), {}),
                ('last line of kw,irq-lines', ('chosen { kw,irq-lines = <32>; };', '', line(31)), {}),
                ('last line of an ARMv7-M', ('chosen { kw,irq-lines = <240>; };', '', line(239)), {}),
                ('last line of an ARMv6-M', ('chosen { kw,irq-lines = <32>; };', '', line(31)), {'swap': (V7, V6)}),
                ('last line of a PLIC: its line 0 does not count', ('chosen { kw,irq-lines = <8>; };', '', line(7)), {'swap': (V7, PLIC)}),
                ('loader area smaller than the code RAM', ('chosen { kw,loader-ram-size = <0x1ffff>; };', '', ''), {}),
                ('memories side by side', ((RAM % '').replace('30000000', '10020000'), '', ''), {}),
                ('partition up to the end of a card of more than 4 GiB', ('', '', BIG % ('partitions', '1 0x1000')), {'more': SIZED}),
                ("boot area: 'size' is that of the user area", ('', '', BIG % ('partitions-boot1', '1 0x1200')), {'more': SIZED}),
                ('two addresses of one bus', ('', '', I2C % two), {}),
                ('one address, one device is off', ('', '', I2C % two.replace('2e', '2d').replace('reg = <0x2d>; };', 'reg = <0x2d>; status = "disabled"; };', 1)), {}),
                ('the same address on two buses', ('', '', I2C % two + (I2C % two).replace('i2c0', 'i2c1').replace('40003000', '4000a000').replace('<3 2>', '<10 2>')
                                                   .replace('a@', 'c: a@').replace('b@', 'd: b@')), {}),
                ('alias that names an alias', ('aliases { a = "b"; b = &uart0; }; chosen { stdout-path = "a"; };', '', ''), {})):
            with self.subTest(what):
                self.assertIsNone(board_message(parts, **kw))

    def test_largest_values_that_are_accepted(self):
        gen, _ = generate(('aliases { abcdefghijklmno = &uart0; };', '', SPI % A.replace('<7>', '<254>')))
        self.assertEqual((gen.alias_list[0][0], gen.partitions[0]['number']), ('abcdefghijklmno', 254))
        whole = CARD.replace('partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>;',
                             'partitions { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <2>;')
        gen, _ = generate(('', '', whole.replace('reg = <0 0x1000>', 'reg = <0 0x1ff 0xfffffe00>')))        # 2 TiB less one block
            # 2 TiB에서 한 블록을 뺀 크기
        self.assertEqual(gen.partitions[0]['count'], 0xFFFFFFFF)
        # 255 dependencies: uart0 has one, each table with a source has one
        # 의존성 255개다. uart0에 하나, 소스가 있는 테이블마다 하나씩 있다.
        rows = ''.join('d%d { compatible = "kw,test-table"; kw,weights = <>; g { kw,bit = <1>; kw,source = <&uart0>; }; };' % i for i in range(200))
        more = {'none/two': {"compatible": "acme,two", "driver": "two", "fields": [
            {"name": "a", "type": "dev", "phandle": "a", "class": "serial"}, {"name": "b", "type": "dev", "phandle": "b", "class": "clock"}]}}
        rows += ''.join('v%d { compatible = "acme,two"; a = <&uart0>; b = <&clkc>; };' % i for i in range(27))
        gen, _ = with_bindings(more, lambda roots: generate(('', '', rows), bindings=load_bindings(roots, CLASSES)))
        self.assertEqual(sum(len(d.deps) for d in gen.devices), 255)

    def test_order_and_phases(self):
        parts = ('chosen { stdout-path = "/soc/serial@40001000"; };', '', I2C % 'p@2d { compatible = "kw,placeholder-pmic"; reg = <0x2d>; };')
        gen, outs = generate(parts)
        self.assertEqual([(d.ident, d.early) for d in gen.devices],
                         [('clkc', True), ('uart0', True), ('i2c0', False), ('p_2d', False)])

    def test_watchdog_is_early(self):
        """With what it needs, wherever it stands: a loader may have armed it. Not one that waits for its driver."""
        text = HEAD + BOARD % ('', '', I2C % '' + 'dog: ' + WDT % 'clocks = <&clkc 8>;')

        def early(more='', **kw):
            gen = Generator(parse_text(text + more, 't.dts'), BINDINGS, CLASSES, **kw).run()
            n = re.search(r'#define KW_DT_NUM_EARLY_DEVICES (\d+)', emit(gen, 't.dts')['devicetree_generated.h'])[1]
            self.assertEqual(int(n), len([d for d in gen.devices if d.early]))
            return [d.ident for d in gen.devices][:int(n)]
        self.assertEqual(early(), ['clkc', 'dog'])
        self.assertEqual(early(modules=['xwdt']), [])
        self.assertEqual(early('\n&dog { status = "disabled"; };'), [])                 # a derived board without it
            # 해당 항목이 없는 파생 보드
        self.assertEqual(early('\n/ { chosen { stdout-path = &uart0; }; };'), ['clkc', 'uart0', 'dog'])

    def test_only_early_devices(self):
        """--devices early: the late devices count as disabled, with all below them; what is early keeps what it needs."""
        text = HEAD + BOARD % ('aliases { bus = &i2c0; con = &uart0; };', '', I2C % '' + 'dog: ' + WDT % 'clocks = <&clkc 8>;')
        text += '\n/ { chosen { stdout-path = &uart0; }; };'
        root = parse_text(text, 't.dts')
        gen = Generator(root, BINDINGS, CLASSES).run()
        early = [d.ident for d in gen.devices if d.early]
        self.assertLess(len(early), len(gen.devices))
        self.assertTrue(gen.drop_late())
        gen = Generator(root, BINDINGS, CLASSES).run()
        self.assertEqual([d.ident for d in gen.devices], early)
        self.assertIn(('/soc/i2c@40003000', 'the image has only early devices'), [(n.path(), why) for n, why in gen.skipped])
        self.assertIn("alias 'bus' points to", emit(gen, 't.dts')['devicetree_report.txt'])
        self.assertNotIn('xi2c', emit(gen, 't.dts')['devicetree_generated.cmake'])
        self.assertFalse(gen.drop_late())

    def test_always_on_covers_the_providers(self):
        gen, outs = generate(('', '', WDT % 'clocks = <&clkc 8>; kw,always-on;' + I2C % ''))
        self.assertEqual([d.ident for d in gen.devices if d.awake], ['clkc', 'w_40008000'])
        # and what those need in turn
        # 이들이 다시 필요로 하는 것까지 포함한다.
        clk2 = 'clk2: c@40010000 { compatible = "kw,placeholder-clkc"; reg = <0x40010000 0x1000>; #clock-cells = <1>; clocks = <&clkc 1>; };'
        far, _ = generate(('', '', clk2 + WDT % 'clocks = <&clk2 8>; kw,always-on;'))
        self.assertEqual(sorted(d.ident for d in far.devices if d.awake), ['clk2', 'clkc', 'w_40008000'])
        self.assertIn('#define KW_DT_HAS_DEV_CFLAGS 1', outs['devicetree_generated.h'])
        self.assertIn('#define KW_DT_HAS_DEV_CFLAGS 0', generate(('', '', ''))[1]['devicetree_generated.h'])

    def test_facts(self):
        root = ('chosen { kw,code-ram = &code; kw,loader-ram-size = <0x4000>; kw,irq-lines = <32>; };'
                ' cpus { #address-cells = <1>; #size-cells = <0>; cpu@0 { compatible = "arm,cortex-m3"; reg = <0>; }; };')
        f = generate((root, '', IPI % 'interrupts = <31 7>;'))[1]['devicetree_facts.h']
        d = dict(re.findall(r'#define (\w+) +(\S+)', f))
        self.assertEqual(d, {
            'KW_DT_HAS_REGISTRY': '1', 'KW_DT_PLACEHOLDER': '1',
            'KW_DT_CODE_RAM_BASE': '0x10000000', 'KW_DT_CODE_RAM_SIZE': '0x00020000', 'KW_DT_LOADER_RAM_SIZE': '0x00004000',
            'KW_DT_NUM_CPUS': '1', 'KW_DT_IRQ_LINES': '32', 'KW_DT_NUM_IRQS': '2', 'KW_DT_NUM_HW_IRQS': '0', 'KW_DT_IRQ_PRIO_BITS': '3', 'KW_DT_IRQ_PRIO_LEVELS': '8', 'KW_DT_IRQ_PRIO_MIN': '2',
            'KW_DT_IRQ_DEV_LEVELS': '1',
            'KW_DT_IPI_REG_BASE': '0x4000b000', 'KW_DT_IPI_REG_SIZE': '0x00001000', 'KW_DT_IPI_IRQ': '31', 'KW_DT_IPI_IRQ_PRIO': '7'})
        gen = Generator(parse_files([]), BINDINGS, CLASSES).run()
        f = emit(gen, 'no board file')['devicetree_facts.h']
        self.assertEqual(re.findall(r'#define (KW_DT_\w+) +(\S+)', f), [('KW_DT_NUM_IRQS', '0'), ('KW_DT_NUM_HW_IRQS', '0'), ('KW_DT_IRQ_DEV_LEVELS', '0')])

    def test_packet_ipi_range(self):
        """Dropping a destination or permitting an overlapping device would silently misroute an IPI."""
        root = 'chosen { kw,irq-lines = <240>; };'
        template = IPI.replace('kw,placeholder-ipi', 'kw,qemu-ipi').replace('4000b000', '40001000')

        def packet(node):
            # Move the generic fixture UART out of the mailbox range.
            # 공통 시험 UART를 메일박스 주소 밖으로 옮긴다.
            text = BOARD.replace('40001000', '40002000') % (root, '', node)
            return Generator(parse_text(HEAD + text, 'packet.dts'), BINDINGS, CLASSES).run()

        lines = ' '.join(f'{i} 3' for i in range(224, 240))

        def facts(specs, extra=''):
            node = template % f'interrupts = <{specs}>;'
            return emit(packet(node + extra), 'packet.dts')['devicetree_facts.h']

        header = facts(lines)
        self.assertRegex(header, r'KW_DT_IPI_IRQ +224\b')
        self.assertRegex(header, r'KW_DT_IPI_IRQ_COUNT +16\b')
        self.assertRegex(header, r'KW_DT_NUM_IRQS +2\b')  # Only the UART.
        for bad in (lines.replace('239 3', ''), lines.replace('225 3', '223 3'), lines.replace('239 3', '239 2')):
            with self.assertRaisesRegex(DtError, '224.*239'):
                facts(bad)
        with self.assertRaisesRegex(DtError, 'interrupt 239 is used by both'):
            facts(lines, (I2C % '').replace('interrupts = <3 2>', 'interrupts = <239 2>'))
        node = template % f'interrupts = <{lines}>;'
        with self.assertRaisesRegex(DtError, '0x300'):
            packet(node.replace('0x1000', '0x100'))
        with self.assertRaisesRegex(DtError, 'ipi'):
            packet(node.replace('ipi:', 'other:'))
        with self.assertRaisesRegex(DtError, '0x40001000.*0x4000a000'):
            packet(node.replace('40001000', '4000a000'))

        alias = emit(packet('alias: ' + node), 'packet.dts')['devicetree_facts.h']
        self.assertRegex(alias, r'KW_DT_IPI_IRQ +224\b')

    def test_frame_wiring(self):
        display = ('vsync: display@40010000 { compatible = "kw,qemu-frame"; '
                   'reg = <0x40010000 0x40>; interrupts = <3 1>; };')
        capture = ('capture: capture@40010040 { compatible = "kw,qemu-frame"; '
                   'reg = <0x40010040 0x40>; interrupts = <11 2>; };')
        blank = ('vblank: config@40010080 { compatible = "kw,qemu-vblank"; '
                 'reg = <0x40010080 0x80>; };')

        def run(node):
            return generate(('', '', node))

        run(display + capture)
        run(display + capture + blank)
        for bad in (display, capture, blank, display.replace('<3 1>', '<6 1>') + capture,
                    display + capture.replace('40010040', '40010140'),
                    display + capture + blank.replace('0x80>', '0x40>')):
            with self.subTest(node=bad), self.assertRaisesRegex(DtError, 'kw,qemu-(frame|vblank)'):
                run(bad)

    def test_qemu_console_wiring(self):
        console = ('emu_console: serial@40000000 { compatible = "kw,qemu-console"; '
                   'reg = <0x40000000 0x14>; interrupts = <0 3>; };')

        def run(node):
            text = BOARD.replace('40000000', '4000b000').replace('<1 2>', '<5 2>') % ('', '', node)
            return Generator(parse_text(HEAD + text, 'console.dts'), BINDINGS, CLASSES).run()

        run(console)
        with self.assertRaisesRegex(DtError, 'kw,qemu-console.*IRQ 0'):
            run(console.replace('<0 3>', '<1 3>'))
        with self.assertRaisesRegex(DtError, 'kw,qemu-console.*0x40000000'):
            run(console.replace('40000000', '4000a000'))
        with self.assertRaisesRegex(DtError, '0x14'):
            run(console.replace('0x14', '0x10'))

    def test_facts_of_one_among_several(self):
        """What counts when there are two: enabled CPUs, the first register block, the first compatible that has a binding."""
        for text, count in (('', '2'), ('status = "disabled";', '1')):
            self.assertIn('#define KW_DT_NUM_CPUS', generate((CPUS % text, '', ''))[1]['devicetree_facts.h'])
            self.assertRegex(generate((CPUS % text, '', ''))[1]['devicetree_facts.h'], r'KW_DT_NUM_CPUS +%s\b' % count)
        h = generate(('', '', 'w: ' + WDT.replace('0x40008000 0x1000', '0x40008000 0x1000>, <0x40010000 0x200') % 'clocks = <&clkc 8>;'))[1]['devicetree_generated.h']
        self.assertRegex(h, r'KW_DT_W_REG_BASE +0x40008000u')
        self.assertRegex(h, r'KW_DT_W_REG_SIZE +0x00001000u')
        for names, driver in ((('acme,x', 'kw,placeholder-wdt', 'kw,test-any'), 'xwdt'), (('kw,test-any', 'kw,placeholder-wdt'), 'tst_any')):
            node = WDT.replace('"kw,placeholder-wdt"', ', '.join('"%s"' % n for n in names)) % 'clocks = <&clkc 8>; interrupts = <8 2>;'
            self.assertEqual([d.binding['driver'] for d in generate(('', '', node))[0].devices if d.node.base_name == 'w'], [driver])

    def test_priority_levels_of_the_devices(self):
        """How many handlers of device lines can stand on the handler stack at once: not the IPI, not the system timer."""
        def levels(*parts, chosen='', uart=''):
            facts = generate((chosen, uart, ' '.join(parts) + IPI % 'interrupts = <31 7>;'))[1]['devicetree_facts.h']
            return re.findall(r'#define KW_DT_IRQ_DEV_LEVELS +(\d+)', facts)
        self.assertEqual(levels(), ['1'])
        self.assertEqual(levels(I2C % ''), ['1'])
        self.assertEqual(levels(I2C % '', DMA % ''), ['2'])
        timer = (TIMER % 'kw,always-on;').replace('<9 2>', '<9 3>')
        self.assertEqual(levels(timer), ['2'])
        self.assertEqual(levels(timer, chosen='chosen { kw,system-timer = &t; };'), ['1'])
        self.assertEqual(levels(GPIO), ['1'])
        self.assertEqual(levels(GPIO.replace('<12 2>', '<12 4>')), ['2'])                       # hardware without a driver
            # 드라이버가 없는 하드웨어
        self.assertEqual(levels(uart='status = "disabled";'), ['0'])                            # no line
            # 라인이 없다.

    def test_partition_numbers(self):
        """kw,index is the number in every image, release and derived board, wherever the partition moves."""
        nor = ('a: partition@0 { label = "a"; kw,index = <4>; reg = <0 0x1000>; };'
               ' partition@1000 { label = "b"; kw,index = <0>; reg = <0x1000 0x1000>; read-only; };')
        text = HEAD + BOARD % ('', '', SPI % nor + 'm: ' + CARD)

        def numbers(more=''):
            outs = emit(Generator(parse_text(text + more, 't.dts'), BINDINGS, CLASSES).run(), 't.dts')
            h, c = outs['devicetree_generated.h'], outs['devicetree_generated.c']
            found = dict(re.findall(r'KW_DT_PART_(\w+)_INDEX +(\d+)u', h))
            self.assertEqual(sorted(found.values()), sorted(re.findall(r'\.index = (\d+) }', c)))
            self.assertEqual(sorted(found.values()), sorted(str(p['index']) for p in json.loads(outs['devicetree_generated.json'])['partitions']))
            return found, h
        found, h = numbers()
        self.assertEqual(found, {'A': '4', 'B': '0', 'FS': '7'})
        for text_ in ('#include <kw/class.h>', 'KW_DT_PART_B_DEVICE  (&kw_dev_nor0)', 'KW_DT_PART_B_CLASS   KW_CLASS_FLASH',
                      'KW_DT_PART_FS_DEVICE (&kw_dev_m)', 'KW_DT_PART_FS_CLASS  KW_CLASS_MMC'):
            self.assertIn(text_, h)
        over = '\n/delete-node/ &a;\n&nor0 { partitions { partition@4000 { label = "c"; kw,index = <1>; reg = <0x4000 0x1000>; }; }; };'
        self.assertEqual(numbers(over)[0], {'B': '0', 'FS': '7', 'C': '1'})
        moved = over.replace('"c"; kw,index = <1>', '"a"; kw,index = <4>')          # deleted and written again elsewhere
            # 삭제한 뒤 다른 곳에 다시 썼다.
        self.assertEqual(numbers(moved)[0], {'A': '4', 'B': '0', 'FS': '7'})

    def test_memories_for_the_heap(self):
        """The list 'ram' of the .json, which scripts/kwheap.py reads: every RAM of the chip by its address."""
        def ram(text):
            return {r['path']: r for r in json.loads(generate((text, '', ''))[1]['devicetree_generated.json'])['ram']}
        found = ram(DATA + ' off: memory@50000000 { device_type = "memory"; reg = <0x50000000 0x100>; status = "disabled"; };'
                    + RAM % 'kw,heap-keep-out = <0x800 0x100 0x10 0x20>;')
        self.assertEqual(list(found), ['/memory@10000000', '/memory@20000000', '/memory@30000000'])
        self.assertEqual([r['use'] for r in found.values()], ['code_ram', 'data_ram', ''])
        self.assertEqual(found['/memory@30000000'], {'path': '/memory@30000000', 'base': 0x30000000, 'size': 0x1000, 'use': '',
                                                     'flags': [], 'core': 0, 'keep_out': [[0x10, 0x20], [0x800, 0x100]], 'dma': True})
        cpus = (' cpus { #address-cells = <1>; #size-cells = <0>; cpu@0 { compatible = "arm,cortex-m3"; reg = <0>; };'
                ' cpu@1 { compatible = "arm,cortex-m3"; reg = <1>; }; };')
        for text, flags, core in (('kw,heap = "off";', ['OFF'], 0), ('kw,no-dma;', ['NO_DMA'], 0), ('kw,one-core = <1>;', ['ONE_CORE'], 1),
                                  ('kw,lost-in-sleep; kw,no-dma;', ['NO_DMA', 'SLEEP'], 0),
                                  ('kw,lost-in-sleep; kw,heap = "on";', [], 0), ('kw,no-dma; kw,heap = "off";', ['OFF', 'NO_DMA'], 0)):
            r = ram(RAM % text + cpus)['/memory@30000000']
            self.assertEqual((r['flags'], r['core']), (flags, core), text)

    def test_memories_for_dma(self):
        """kw_dt_ram[], which kw_dma_map() asks: every enabled RAM that a bus master reaches, data RAM first, and a row of size 0."""
        def rows(text):
            c = generate((text, '', ''))[1]['devicetree_generated.c']
            return re.findall(r'\{ (\w+), (\w+) \}', c[c.index('const struct kw_dma_ram kw_dt_ram[] = {'):].split('};')[0])
        data, code = [('0x20000000u', '0x00008000u')], [('0x10000000u', '0x00020000u')]
        off = ' off: memory@50000000 { device_type = "memory"; reg = <0x50000000 0x100>; status = "disabled"; };'
        self.assertEqual(rows(DATA + off), data + code + [('0u', '0u')])
        more = ('0x30000000u', '0x00001000u')
        for text, found in (('', True), ('kw,heap = "off";', True), ('kw,one-core = <0>;', True), ('kw,no-dma;', False),
                            ('kw,no-dma; kw,heap = "on";', False), ('kw,no-dma; kw,heap = "off";', False)):
            self.assertEqual(rows(DATA + RAM % text), data + [more] * found + code + [('0u', '0u')], text)

    def test_boot_slots(self):
        """KW_DT_SLOT<n>_*: the partitions 1 to 4, whatever they are called, in units of their one device."""
        def slots(tail):
            h = generate(('', '', tail))[1]['devicetree_generated.h']
            return {n: int(v, 0) for n, v in re.findall(r'#define KW_DT_SLOT(\w+) +(\w+)u\n', h) if not n.endswith('_GUARD')}

        def part(label, number, start, size):
            return 'partition@%x { label = "%s"; kw,index = <%d>; reg = <0x%x 0x%x>; }; ' % (start, label, number, start, size)
        nor = part('two', 4, 0x90000, 0x70000)
        self.assertEqual(slots(SPI % nor), {'_UNIT': 1, '4_START': 0x90000, '4_COUNT': 0x70000, '4_HWPART': 0})
        # by number, not by place; a partition with another number is no slot and may lie elsewhere
        # 위치가 아닌 번호로 구분한다. 다른 번호의 파티션은 slot이 아니므로 다른 곳에 있어도 된다.
        nor = part('x', 2, 0, 0x10000) + part('y', 1, 0x10000, 0x10000) + part('z', 5, 0x20000, 0x1000) + part('w', 0, 0x21000, 0x1000)
        self.assertEqual(slots(SPI % nor + CARD), {'_UNIT': 1, '1_START': 0x10000, '1_COUNT': 0x10000, '1_HWPART': 0,
                                                   '2_START': 0, '2_COUNT': 0x10000, '2_HWPART': 0})
        # eMMC: blocks of 512 bytes, in both boot areas or in the user area
        # eMMC는 양쪽 부트 영역이나 사용자 영역에서 512바이트 블록을 쓴다.
        table = '%s { compatible = "fixed-partitions"; #address-cells = <1>; #size-cells = <1>; %s};'
        card = '#address-cells = <1>; #size-cells = <0>; card@0 { compatible = "mmc-card"; reg = <0>; %s };'
        areas = [table % ('partitions-boot%d' % n, part('bl%d' % n, n, 0, 0x10000) + part('fw%d' % n, n + 2, 0x10000, 0x70000)) for n in (1, 2)]
        found = slots(MMC % (card % ' '.join(areas)))
        self.assertEqual(found.pop('_UNIT'), 512)
        self.assertEqual(found, {'%d_%s' % (n, what): value for n in (1, 2, 3, 4) for what, value in (
            ('START', 0 if n < 3 else 128), ('COUNT', 128 if n < 3 else 896), ('HWPART', 2 - n % 2))})
        user = part('a', 3, 0x120000, 0x70000) + part('b', 4, 0x190000, 0x70000)
        self.assertEqual(slots(MMC % (card % (table % ('partitions', user)))),
                         {'_UNIT': 512, '3_START': 2304, '3_COUNT': 896, '3_HWPART': 0, '4_START': 3200, '4_COUNT': 896, '4_HWPART': 0})
        self.assertEqual(slots(SPI % A), {})

    def test_areas_closed_for_writing(self):
        """kw_guards[]: boot slots, kw,guarded, read-only, and the boot areas of every eMMC; what no property names stays open."""
        nor = ('partition@0 { label = "two"; kw,index = <2>; reg = <0 0x1000>; }; partition@1000 { label = "open"; kw,index = <5>; reg = <0x1000 0x1000>; };'
               ' partition@2000 { label = "facts"; kw,index = <6>; reg = <0x2000 0x1000>; read-only; };'
               ' partition@3000 { label = "keys 1"; kw,index = <0>; reg = <0x3000 0x1000>; kw,guarded; };'
               ' partition@4000 { label = "four"; kw,index = <4>; reg = <0x4000 0x1000>; };')
        outs = generate(('', '', SPI % nor + 'm: ' + CARD))[1]
        c, h = outs['devicetree_generated.c'], outs['devicetree_generated.h']
        table = c[c.index('kw_guards[KW_DT_NUM_GUARDS] = {'):]
        rows = re.findall(r'\[KW_GUARD_ID_(\w+)\] += { .start = (\w+)u, .count = (\w+)u, .dev = (\d+), .area = (\d), .flags = (\w+), .slot = (\d) }, +/\* (\w+) \*/',
                          table[:table.index('};')])
        self.assertEqual([(n, int(s, 0), int(k, 0), a, f, slot, d) for n, s, k, _, a, f, slot, d in rows], [
            ('TWO', 0, 0x1000, '0', '0', '2', 'nor0'), ('FACTS', 0x2000, 0x1000, '0', 'KW_GUARD_F_RO', '0', 'nor0'),
            ('KEYS_1', 0x3000, 0x1000, '0', '0', '0', 'nor0'), ('FOUR', 0x4000, 0x1000, '0', '0', '4', 'nor0'),
            ('M_BOOT1', 0, 0xFFFFFFFF, '1', 'KW_GUARD_F_WHOLE', '0', 'm'), ('M_BOOT2', 0, 0xFFFFFFFF, '2', 'KW_GUARD_F_WHOLE', '0', 'm')])
        order = re.findall(r'^    &kw_dev_(\w+),', c[c.index('kw_devices[KW_DT_NUM_DEVICES] = {'):c.index('kw_dev_class[')], re.M)
        self.assertEqual([order[int(row[3])] for row in rows], [row[7] for row in rows])        # the index is the one of kw_devices[]
            # kw_devices[]의 인덱스다.
        self.assertEqual(re.findall(r'^    KW_GUARD_ID_(\w+),$', h, re.M), [row[0] for row in rows])
        self.assertRegex(h, r'#define KW_DT_SLOT2_GUARD +0u\n')
        self.assertRegex(h, r'#define KW_DT_SLOT4_GUARD +3u\n')
        self.assertRegex(h, r'#define KW_DT_NUM_GUARDS 6\n')
        flags = dict(re.findall(r'\[KW_PART_(\w+)\] += {.*?\.flags = ([\w| ]+),', c))
        self.assertEqual(flags, {'TWO': 'KW_PART_GUARDED', 'OPEN': '0', 'FACTS': 'KW_PART_RO | KW_PART_GUARDED', 'KEYS_1': 'KW_PART_GUARDED',
                                 'FOUR': 'KW_PART_GUARDED', 'FS': '0'})
        facts = json.loads(outs['devicetree_generated.json'])
        self.assertEqual([(g['enum'], g['can_open']) for g in facts['guards']][:2], [('KW_GUARD_ID_TWO', True), ('KW_GUARD_ID_FACTS', False)])
        # an eMMC without partitions has boot areas all the same; a board with nothing to close has no table
        # 파티션이 없는 eMMC에도 부트 영역은 있다. 접근을 막을 대상이 없는 보드에는 테이블이 없다.
        outs = generate(('', '', 'm: ' + MMC % ''))[1]
        self.assertRegex(outs['devicetree_generated.h'], r'#define KW_DT_NUM_GUARDS 2\n')
        outs = generate(('', '', SPI % A))[1]
        self.assertRegex(outs['devicetree_generated.h'], r'#define KW_DT_NUM_GUARDS 0\n')
        self.assertNotIn('kw_guards', outs['devicetree_generated.c'] + outs['devicetree_generated.h'])

    def test_class_of_each_storage_device(self):
        """kw_storage_class[] goes with kw_storage[]: the partition layer branches on it."""
        nor = 'partition@0 { label = "a"; kw,index = <4>; reg = <0 0x1000>; };'
        outs = generate(('', '', SPI % nor + 'm: ' + CARD))[1]
        c, h = outs['devicetree_generated.c'], outs['devicetree_generated.h']
        self.assertIn('extern const uint8_t kw_storage_class[KW_DT_NUM_STORAGE];', h)
        # macros, not enumerators: the partition layer asks for them with #if
        # 파티션 계층이 #if로 확인하므로 열거 상수 대신 매크로를 쓴다.
        self.assertEqual(re.findall(r'#define KW_DT_NUM_(STORAGE|PARTITIONS) +(\d+)\n', h), [('STORAGE', '2'), ('PARTITIONS', '2')])
        self.assertEqual(re.findall(r'\[(KW_STORAGE_\w+)\] = &(\w+),', c), [('KW_STORAGE_NOR0', 'kw_dev_nor0'), ('KW_STORAGE_M', 'kw_dev_m')])
        self.assertEqual(re.findall(r'\[(KW_STORAGE_\w+)\] = (KW_CLASS_\w+),', c), [('KW_STORAGE_NOR0', 'KW_CLASS_FLASH'), ('KW_STORAGE_M', 'KW_CLASS_MMC')])

    def test_device_objects(self):
        """The table of the driver is the first member: built in, with a driver of class none, and waiting for its driver."""
        gpio = 'g: g { compatible = "kw,test-any"; interrupts = <5 2>; };'
        tab = TAB % 'kw,weights = <7>; g@0 { reg = <0>; kw,bit = <1>; };'
        spmi = 'sp: spmi@40009000 { compatible = "kw,placeholder-spmi"; reg = <0x40009000 0x1000>; interrupts = <9 1>; clocks = <&clkc 9>; };'
        c = generate(('', '', gpio + tab + spmi), modules=['xspmi'])[1]['devicetree_generated.c']
        self.assertIn('const struct kw_device kw_dev_uart0 = { &xuart_api, &uart0_cfg, &uart0_data, &uart0_state, &kw_drv_xuart };', c)
        self.assertRegex(c, r'\nconst struct kw_device kw_dev_tab = { NULL, &tab_cfg, NULL, &tab_state, &kw_drv_tst_table };')
        self.assertRegex(c, r'\nstruct kw_device kw_dev_sp = { kw_api_none, &sp_cfg, sp_data, &sp_state, NULL };')
        order = re.findall(r'^    &kw_dev_(\w+),', c[c.index('kw_devices[KW_DT_NUM_DEVICES] = {'):c.index('kw_dev_class[')], re.M)
        classes = re.findall(r'KW_CLASS_(\w+), +/\* +\d+ (\w+) \*/', c[c.index('kw_dev_class['):])
        self.assertEqual([ident for _, ident in classes], order)
        self.assertEqual({ident: name for name, ident in classes}, {'clkc': 'CLOCK', 'uart0': 'SERIAL', 'g': 'TEST', 'tab': 'NONE', 'sp': 'SPMI'})
        table = c[c.index('const struct kw_device *const kw_irq_devs[KW_DT_NUM_IRQS] = {'):]
        lines = [x.strip() for x in table[table.index('\n'):table.index('};')].replace('/*', ' /*').split('\n') if x.strip()]
        self.assertEqual([x.split(',')[0] for x in lines], ['NULL', '&kw_dev_uart0', 'NULL', 'NULL', 'NULL', '&kw_dev_g', 'NULL', 'NULL', 'NULL', '&kw_dev_sp'])
        self.assertRegex(c, r'{ KW_DT_COMPAT_XSPMI, &kw_dev_sp, 3, sizeof\(sp_data\) },')
        # a driver without data, of class none
        # 데이터가 없는 none 클래스의 드라이버
        c = generate(('', '', tab), modules=['tst_table'])[1]['devicetree_generated.c']
        self.assertRegex(c, r'\nstruct kw_device kw_dev_tab = { kw_api_none, &tab_cfg, NULL, &tab_state, NULL };')
        self.assertRegex(c, r'{ KW_DT_COMPAT_TST_TABLE, &kw_dev_tab, 0, 0 },')

    def test_address_of_two_cells(self):
        """On an SPMI bus the first cell of reg alone names the device, as its unit address does; elsewhere both count."""
        slave = {'none/slave': {"compatible": "acme,slave", "driver": "slave", "on-bus": "spmi", "fields": [
            {"name": "bus", "type": "dev", "parent": True, "class": "spmi"},
            {"name": "sid", "type": "u8", "reg": 0, "local": True, "max": 15}]}}
        bus = ('spmi@40009000 { compatible = "kw,placeholder-spmi"; reg = <0x40009000 0x1000>; interrupts = <9 1>; clocks = <&clkc 9>;'
               ' #address-cells = <2>; #size-cells = <0>; %s };')
        for node, value in (('s: s@3 { compatible = "acme,slave"; reg = <3 0>; };', '3u'),
                            ('s: s@0 { compatible = "acme,slave"; reg = <0 0>; };', '0u')):
            c = with_bindings(slave, lambda roots: generate(('', '', bus % node), bindings=load_bindings(roots, CLASSES))[1]['devicetree_generated.c'])
            self.assertRegex(c, r'static const struct slave_cfg s_cfg = {[^}]*\.sid = %s,' % value)
        self.assertRegex(board_message(('', '', bus % 's@10 { compatible = "acme,slave"; reg = <16 0>; };'), more=slave), 'value 16 is')
        self.assertRegex(board_message(('', '', bus % 's@300000001 { compatible = "acme,slave"; reg = <3 1>; };'), more=slave),
                         'value 12884901889 does not fit in uint8_t')

    def test_two_drivers_of_one_class(self):
        """Each device carries the table of its own driver; the class appears once."""
        more = {'test/thing': _b(**{'class': 'test', 'isr': True, 'fields': []})}
        text = HEAD + BOARD % ('', '', ' t: t { compatible = "kw,test-any"; interrupts = <5 2>; }; u: u { compatible = "acme,thing"; interrupts = <6 2>; };')

        def run(roots):
            return emit(Generator(parse_text(text, 't.dts'), load_bindings(roots, CLASSES), CLASSES).run(), 't.dts')
        outs = with_bindings(more, run)
        c = outs['devicetree_generated.c']
        self.assertRegex(c, r'kw_dev_t = { &tst_any_api, [^\n]*&kw_drv_tst_any };')
        self.assertRegex(c, r'kw_dev_u = { &thing_api, [^\n]*&kw_drv_thing };')
        self.assertIn('#define KW_DT_CLASS_TEST     2\n', outs['devicetree_generated.h'])

    def test_rows_and_arrays(self):
        c = generate(('', '', TAB % 'kw,weights = <7 9>; g@1 { reg = <1>; kw,bit = <2>; }; g@0 { reg = <0>; kw,bit = <1>; kw,critical; kw,source = <&uart0>; };'))[1]['devicetree_generated.c']
        self.assertIn('static const uint16_t tab_weights[2] = { 7u, 9u };', c)
        self.assertLess(c.index('.bit = 1u, .flags = TST_TABLE_ROWS_F_CRITICAL'), c.index('.bit = 2u'))
        self.assertIn('.src = &kw_dev_uart0', c)
        c = generate(('', '', TAB % 'kw,weights = <>;'))[1]['devicetree_generated.c']
        for text in ('.rows = NULL,', '.weights = NULL,', '.nrows = 0u,', '.nweights = 0u,'):
            self.assertIn(text, c)

    def test_largest_table_of_an_image(self):
        """<DRIVER>_<MEMBER>_MAX in the kw/dtcfg/<driver>.h of the image: a driver sizes its data with it."""
        def largest(*parts, **kw):
            outs = generate(('', '', ' '.join(parts)), **kw)[1]
            return {name: re.findall(r'#define (\w+_MAX) (\d+)u\n', text) for name, text in outs.items()
                    if name.startswith(('kw/dtcfg/tst_table', 'kw/dtcfg/tst_sparse'))}
        two = 's2: sparse2 { compatible = "kw,test-sparse"; #address-cells = <1>; #size-cells = <0>; %s };'
        row = 'g@%d { reg = <%d>; kw,bit = <1>; };'
        self.assertEqual(largest(SPARSE % (row % (1, 1)), two % (row % (4, 4)), TAB % 'kw,weights = <1 2 3>;'),     # empty rows count
            # 빈 행도 센다.
                         {'kw/dtcfg/tst_sparse.h': [('TST_SPARSE_ROWS_MAX', '5')], 'kw/dtcfg/tst_table.h': [('TST_TABLE_ROWS_MAX', '1')]})
        self.assertEqual(largest(SPARSE % (row % (1, 1)), two % ('status = "disabled";' + row % (4, 4)))['kw/dtcfg/tst_sparse.h'],
                         [('TST_SPARSE_ROWS_MAX', '2')])
        self.assertEqual(largest(SPARSE % (row % (4, 4)), two % (row % (1, 1)))['kw/dtcfg/tst_sparse.h'], [('TST_SPARSE_ROWS_MAX', '5')])
        # no device: 1, so that the source still compiles. A loadable driver serves other images, too: it has no number
        # 장치가 없으면 소스가 컴파일되도록 1을 쓴다. 로드 가능한 드라이버는 다른 이미지에서도 쓰므로 번호가 없다.
        self.assertEqual(largest(modules=['tst_table']), {'kw/dtcfg/tst_sparse.h': [('TST_SPARSE_ROWS_MAX', '1')]})
        # the file of the image is the common one and the number
        # 이미지 파일은 공통 파일과 번호로 구성된다.
        common, own = emit_dtcfg(BINDINGS['kw,test-sparse']), generate(('', '', ''))[1]['kw/dtcfg/tst_sparse.h']
        self.assertNotIn('#define TST_SPARSE_ROWS_MAX', common)
        code = [[x for x in t.split('\n') if x and not x.startswith(('/*', ' *'))] for t in (common, own)]
        self.assertEqual(code[0], [x for x in code[1] if '_MAX' not in x])
        # it is no part of the layout: the id of a driver does not depend on a board
        # 배치에 포함되지 않는다. 드라이버 ID는 보드에 따라 바뀌지 않는다.
        self.assertNotIn('MAX', id_text(BINDINGS['kw,test-sparse']))

    def test_optional_dma(self):
        """A device that may have a DMA controller: without one, or with a disabled one, it gets NULL and the defaults and a note, and
        <DRIVER>_ANY_DMA of the image tells its driver whether to contain that code."""
        two = SPI_DMA % 'dmas = <&dma0 2 4>, <&dma0 3 5>; dma-names = "rx", "tx"; kw,dma-min = <16>;'

        def run(*parts, **kw):
            outs = generate(('', '', ' '.join(parts)), **kw)[1]
            c = outs['devicetree_generated.c']
            config = c[c.index('xspi_cfg s_cfg'):] if 'xspi_cfg s_cfg' in c else c
            members = dict(re.findall(r'\.(dma\w*) = ([^,\n]+),', config[:config.index('};')]))
            return members, re.findall(r'#define XSPI_ANY_DMA (\d)\n', outs.get('kw/dtcfg/xspi.h', '')), 'without DMA' in outs['devicetree_report.txt']
        none = {'dma': 'NULL', 'dma_min': '128u', 'dma_rx_chan': '255u', 'dma_rx_req': '0u', 'dma_tx_chan': '255u', 'dma_tx_req': '0u'}
        self.assertEqual(run(DMA % '', SPI_DMA % ''), (none, ['0'], False))
        self.assertEqual(run(DMA % '', two), ({'dma': '&kw_dev_dma0', 'dma_min': '16u', 'dma_rx_chan': '2u', 'dma_rx_req': '4u',
                                               'dma_tx_chan': '3u', 'dma_tx_req': '5u'}, ['1'], False))
        self.assertEqual(run(DMA % 'status = "disabled";', two), (dict(none, dma_min='16u'), ['0'], True))
        self.assertEqual(run(DMA % '', two.replace('dmas', 'status = "disabled"; dmas'))[1], ['0'])         # nobody uses it
            # 쓰는 곳이 없다.
        self.assertEqual(run(DMA % '', SPI_DMA % '', modules=['xspi'])[1], [])                              # a loadable driver has none
            # 로드 가능한 드라이버에는 없다.
        self.assertNotIn('#define XSPI_ANY_DMA', emit_dtcfg(BINDINGS['kw,placeholder-spi']))

    def test_controller_for_memory_commands(self):
        """The same flash chip is on the bus of either SPI controller; its driver uses memory commands only and says so."""
        chip = 'nor0: flash@0 { compatible = "jedec,spi-nor"; reg = <0>; size = <0x400000>; spi-max-frequency = <1000000>; };'
        for bus, name in ((SPI_DMA, 's'), (QSPI, 'q')):
            outs = generate(('', '', bus % chip))[1]
            self.assertRegex(outs['devicetree_generated.c'], r'nor0_cfg = {\s*\.bus = &kw_dev_%s,' % name)
        outs = generate(('', '', DMA % '' + QSPI % ('dmas = <&dma0 4 6>; dma-names = "rx-tx"; ' + chip)))[1]
        self.assertRegex(outs['devicetree_generated.c'], r'\.dma = &kw_dev_dma0,[^}]*\.dma_chan = 4u,[^}]*\.dma_req = 6u,')
        self.assertIn('#define XQSPI_ANY_DMA 1\n', outs['kw/dtcfg/xqspi.h'])

    def closed(self, outs):
        """The chip selects of flash chips as every reader of the generated files finds them: [{bus: mask}] from the header, the
        configurations, the table, the JSON and the report, and {(bus, cs): owner} of the last three."""
        h, c = outs['devicetree_generated.h'], outs['devicetree_generated.c']
        chain = re.search(r'kw_dt_spi_flash_cs\(const struct kw_device \*bus\)\n{\n    return (.*)0u;\n}', h)
        found = re.findall(r'bus == &kw_dev_(\w+) \? (0x\w\w)u : ', chain[1]) if chain else []
        self.assertEqual(chain is None, '#define KW_DT_SPI_FLASH_CS 0\n' in h)
        masks = [{n: int(m, 16) for n, m in found}]
        configs = re.findall(r'^static const struct \w+_cfg (\w+)_cfg = \{(.*?)^\};', c, re.M | re.S)
        flash = [(n, re.search(r'\.flash_cs = (0x\w\w)u', text)) for n, text in configs]
        masks.append({n: int(m[1], 16) for n, m in flash if m and int(m[1], 16)})
        rows = [[(b, int(n), o if o != 'NULL' else None) for o, b, n in re.findall(r'\{ (?:&kw_dev_)?(\w+), &kw_dev_(\w+), (\d+)u \}', c)],
                [(r['bus'], r['cs'], r['owner']) for r in json.loads(outs['devicetree_generated.json'])['spi_flash_cs']],
                [(b, int(n), o if o != 'no' else None) for b, n, o in re.findall(r'^  (\w+) +line (\d+)  (\w+)', outs['devicetree_report.txt'], re.M)]]
        for one in rows:
            total = {}
            for bus, cs, _ in one:
                self.assertFalse(total.get(bus, 0) >> cs & 1, 'two rows for one line')
                total[bus] = total.get(bus, 0) | 1 << cs
            masks.append(total)
            self.assertIn('#define KW_DT_SPI_FLASH_CS %d\n' % len(one), h)
            self.assertIn('set(KW_DT_SPI_FLASH_CS %d)' % len(one), outs['devicetree_generated.cmake'])
        return masks, [{(b, n): o for b, n, o in one} for one in rows]

    def test_chip_selects_of_flash_chips(self):
        """Random boards: every flash, enabled or not, closes its line; nothing else does; all copies of the list say the same."""
        rnd, seen = random.Random(7), set()
        for _ in range(150):
            want, soc = {}, ''
            for bus, form in (('s', SPI_DMA), ('q', QSPI), ('r', SPI_DMA.replace('s: spi@4000e000', 'r: spi@4000d000').replace('<0x4000e000', '<0x4000d000'))):
                nodes, off = '', rnd.random() < 0.15                                    # a disabled controller closes nothing
                    # 비활성 컨트롤러는 아무것도 차단하지 않는다.
                for cs in range(8):
                    kind = rnd.choice(('flash', 'off', 'both', 'sensor', None, None, None))
                    n = 'sqr'.index(bus) * 32 + cs
                    pair = [FLASH % (n, cs, cs, '')] if kind in ('flash', 'both') else []
                    if kind in ('off', 'both'):
                        pair.insert(rnd.randrange(len(pair) + 1), (FLASH % (n + 100, cs, cs, OFF)).replace('flash@', 'spare@'))
                    nodes += ''.join(pair)
                    if kind == 'sensor':
                        nodes += SENSE % (n, cs, cs)
                    if kind in ('flash', 'off', 'both') and not off:
                        want[bus, cs] = 'n%d' % n if kind != 'off' else None
                    seen.add(kind)
                soc += form % ('num-cs = <8>;' + (OFF if off else '') + nodes)
            outs = with_bindings(SENSOR, lambda roots: generate(('', '', soc), bindings=load_bindings(roots, CLASSES)))[1]
            masks, rows = self.closed(outs)
            total = {}
            for bus, cs in want:
                total[bus] = total.get(bus, 0) | 1 << cs
            for one in masks:
                self.assertEqual(one, total)
            for one in rows:
                self.assertEqual(one, want)
            for driver, buses in ('xspi', 'sr'), ('xqspi', 'q'):
                self.assertIn('#define %s_ANY_FLASH_CS %d\n' % (driver.upper(), any(b in total for b in buses)), outs['kw/dtcfg/%s.h' % driver])
        self.assertEqual(len(seen), 5)

    def test_emmc_hosts(self):
        """The hosts whose commands go through the door of the subsystem. A board without an enabled host has nothing of it."""
        for dw, sdhci in ('', OFF), (OFF, ''), (OFF, OFF):
            outs = generate(('', '', MMC % dw + SDHCI % sdhci))[1]
            h, c, facts = outs['devicetree_generated.h'], outs['devicetree_generated.c'], json.loads(outs['devicetree_generated.json'])
            host = [(n, d) for n, d, off in (('mmc_40005000', 'dw_mshc', dw), ('mmc_40006000', 'dwcmshc', sdhci)) if not off]
            table = re.search(r'^const struct kw_device \*const kw_mmc_hosts\[KW_DT_MMC_HOSTS\] = \{(.*?)^\};', c, re.M | re.S)
            self.assertEqual(re.findall(r'&kw_dev_(\w+),', table[1]) if table else [], [n for n, _ in host])
            self.assertEqual(re.findall(r'#define KW_DT_MMC_HOSTS (\d+)', h), [str(len(host))] if host else [])
            self.assertEqual([(r['host'], r['driver']) for r in facts['mmc_hosts']], host)
            # The driver of a host that is not there is no part of the image: an object with its path is somebody else's.
            # 존재하지 않는 호스트의 드라이버는 이미지에 들어가지 않는다. 그 경로를 가진 오브젝트는 다른 곳의 것이다.
            stack = {'drivers/mmc/mmc_core.c', *('drivers/mmc/%s.c' % d for _, d in host), 'subsys/emmc/kw_emmc.c',
                     'subsys/emmc/kw_emmc_storage.c', 'subsys/emmc/kw_emmc_erase.c'} if host else set()
            self.assertEqual(stack, set(facts['mmc_sources']))
            report = outs['devicetree_report.txt']
            self.assertEqual('eMMC hosts: raw commands refused' in report, bool(host))
            self.assertEqual(facts['dma_closed'], [])           # no DMA controller
                                                                # DMA 컨트롤러가 없다.

    def closed_to_dma(self, outs):
        """The closed register blocks as every reader of the generated files finds them, and the grants of the last three."""
        h, c, facts = outs['devicetree_generated.h'], outs['devicetree_generated.c'], json.loads(outs['devicetree_generated.json'])
        report, number = outs['devicetree_report.txt'], lambda *x: tuple(int(n, 0) for n in x)
        body = re.search(r'kw_dt_dma_closed\(uint32_t first, uint32_t last\)\n\{\n    return (.*?);\n\}', h, re.S)
        chain = [number(m[2] or '0', m[1]) for m in re.finditer(r'\(first <= (0x\w+)u(?: && last >= (0x\w+)u)?\)', body[1])] if body else []
        table = re.search(r'^const struct kw_dma_closed kw_dma_closed\[KW_DT_DMA_CLOSED\] = \{(.*?)^\};', c, re.M | re.S)
        rows = [number(*m) for m in re.findall(r'\{ (0x\w+)u, (0x\w+)u \}', table[1])] if table else []
        section = re.search(r'^register blocks closed to DMA:\n(.*?)\n\n', report, re.M | re.S)
        lists = [chain, [(a, a + n - 1) for a, n in rows], [(a, a + n - 1) for a, n, _ in facts['dma_closed']],
                 [number(*m) for m in re.findall(r'^  (0x\w+)\.\.(0x\w+)  ', section[1] if section else '', re.M)]]
        for driver in {b['driver'] for b in BINDINGS.values() if b['driver'] and b['class'] == 'dma'}:
            own, up = outs['kw/dtcfg/%s.h' % driver], driver.upper()
            window = [int(re.search(r'#define %s_%s +(\w+?)u?\n' % (up, n), own)[1], 0) for n in ('ANY_CLOSED', 'CLOSED_LO', 'CLOSED_HI')]
            self.assertEqual(window, [1, rows[0][0], rows[-1][0] + rows[-1][1] - 1] if rows else [0, 0, 0])
        table = re.search(r'^const struct kw_dma_grant kw_dma_grants\[KW_DT_DMA_GRANTS\] = \{(.*?)^\};', c, re.M | re.S)
        grants = [[(o, d, *number(r, n, m)) for o, d, r, n, m in
                   re.findall(r'\{ &kw_dev_(\w+), &kw_dev_(\w+), (0x\w+)u, (\d+)u, (0x\w+)u \}', table[1] if table else '')],
                  [(g['owner'], g['dma'], g['reg'], g['chan'], g['dirs']) for g in facts['dma_grants']],
                  [(o, d, int(r, 0), int(n), {'rx': 4, 'tx': 2, 'rx-tx': 6}[e]) for r, o, n, d, e in
                   re.findall(r'^  open: (0x\w+) of (\w+) for channel (\d+) of (\w+) \((\S+)\)$', section[1] if section else '', re.M)]]
        for name, n in ('CLOSED', len(rows)), ('GRANTS', len(grants[0])):
            self.assertRegex(h, r'#define KW_DT_DMA_%s +%d\n' % (name, n))
        for one in lists[1:]:
            self.assertEqual(one, lists[0])
        for one in grants[1:]:
            self.assertEqual(one, grants[0])
        return lists[0], sorted(grants[0])

    def test_blocks_closed_to_dma(self):
        """Random boards: every eMMC host, every SPI controller with a flash and every DMA controller is closed, enabled or not; nothing
        else is; the data register of an SPI controller is open for the channels of its node. All copies say the same."""
        rnd, seen = random.Random(11), set()
        for _ in range(250):
            soc, blocks, grants, storage = '', [], [], False
            on = {n: rnd.random() < 0.7 for n in ('dma0', 'dma1')}
            for name, form, base in ('dma0', DMA, 0x40007000), ('dma1', DMA2, 0x4000d000):
                if rnd.random() < 0.85:
                    soc += form % ('' if on[name] else OFF)
                    blocks.append((base, 0x1000))
                else:
                    on[name] = None                             # there is no such node
                                                                # 그런 노드가 없다.
            used = False
            for form, base in (MMC, 0x40005000), (SDHCI, 0x40006000):
                kind = rnd.choice((OFF if used else '', OFF, None, None))       # one of the two can be enabled
                    # 둘 중 하나만 활성화할 수 있다.
                if kind is not None:
                    used |= kind == ''
                    soc += form % kind
                    blocks.append((base, 0x1000))
                    storage = True
            chan = 0
            for bus, form, base, names in ('s', SPI_DMA, 0x4000e000, ('rx', 'tx')), ('q', QSPI, 0x4000f000, ('rx-tx',)):
                flash, off, text = rnd.choice(('', OFF, None)), rnd.random() < 0.2, ''
                dma = rnd.choice([n for n in on if on[n] is not None] + [None])
                if dma:
                    text = 'dmas = %s; dma-names = %s; ' % (', '.join('<&%s %d 1>' % (dma, chan + i) for i in range(len(names))),
                                                             ', '.join('"%s"' % n for n in names))
                soc += form % (text + (OFF if off else '') + (FLASH % (chan, 0, 0, flash) if flash is not None else SENSE % (chan, 0, 0)))
                if flash is not None:
                    blocks.append((base, 0x100))
                    storage = True
                    if dma and on[dma] and not off:
                        grants += [(bus, dma, base + (8 if bus == 's' else 20), chan + i, {'rx': 4, 'tx': 2, 'rx-tx': 6}[n]) for i, n in enumerate(names)]
                chan += 2
            outs = with_bindings(SENSOR, lambda roots: generate(('', '', soc), bindings=load_bindings(roots, CLASSES)))
            self.assertNotIsInstance(outs, str, outs)
            want = []                                           # merged where they touch
                                                                # 맞닿은 곳에서 병합한다.
            for a, n in sorted(blocks):
                if want and want[-1][1] + 1 == a:
                    want[-1] = want[-1][0], a + n - 1
                else:
                    want.append((a, a + n - 1))
            any_closed = storage and any(on.values())
            got = self.closed_to_dma(outs[1])
            self.assertEqual(got, (want, sorted(grants)) if any_closed else ([], []))
            seen.add((any_closed, bool(got[1]), len(want)))
            if not any_closed:
                self.assertNotIn('kw_dma_closed', outs[1]['devicetree_generated.h'] + outs[1]['devicetree_generated.c'])
        self.assertGreater(len(seen), 6)

    def test_closed_blocks_at_the_ends_of_the_address_space(self):
        """No comparison that is always true: the compiler refuses it."""
        soc = DMA % '' + (MMC % '').replace('40005000', '0').replace('0x0 0x1000', '0 0x1000') + (SDHCI % OFF).replace('40006000', 'fffff000')
        outs = generate(('', '', soc))[1]
        self.assertEqual(self.closed_to_dma(outs)[0], [(0, 0xfff), (0x40007000, 0x40007fff), (0xfffff000, 0xffffffff)])
        self.assertNotIn('last >= 0x00000000u', outs['devicetree_generated.h'])

    def test_no_closed_block_in_the_common_header(self):
        self.assertRegex(emit_dtcfg(BINDINGS['arm,pl080']), r'#ifdef KW_MODULE_BUILD\n#define PL080_ANY_CLOSED 0\n#endif\n')

    def test_no_flash_on_a_bus(self):
        """Nothing but the byte in the configuration; a loadable controller driver has no answer to the question."""
        outs = generate(('', '', SPI_DMA % ''))[1]
        self.assertEqual(self.closed(outs)[0], [{}] * 5)
        for name in 'kw_spi_flash_cs', 'kw_dt_spi_flash_cs':
            self.assertNotIn(name, outs['devicetree_generated.h'] + outs['devicetree_generated.c'])
        self.assertIn('.flash_cs = 0x00u', outs['devicetree_generated.c'])
        self.assertNotIn('chip selects closed', outs['devicetree_report.txt'])
        self.assertIn('#define XSPI_ANY_FLASH_CS 0\n', outs['kw/dtcfg/xspi.h'])
        self.assertNotIn('kw/dtcfg/xspi.h', generate(('', '', SPI_DMA % ''), modules=['xspi'])[1])
        self.assertNotIn('#define XSPI_ANY_FLASH_CS', emit_dtcfg(BINDINGS['kw,placeholder-spi']))

    def test_flash_that_an_early_image_leaves_out(self):
        """An image with the early devices only has the console on this board; with an early bus the line of the flash is closed there."""
        early = {'spi/acme_spi': dict(PINS['spi/acme_spi'], early=True)}
        soc = 'p: spi@4000e000 { compatible = "acme,spi"; reg = <0x4000e000 0x100>; #address-cells = <1>; #size-cells = <0>; %s };' % (FLASH % (0, 3, 3, ''))

        def image(roots):
            root = parse_text(HEAD + BOARD % ('', '', soc), 't.dts')
            gen = Generator(root, load_bindings(roots, CLASSES), CLASSES).run()
            owner = self.closed(emit(gen, 't.dts'))[1][0]
            gen.drop_late()
            return owner, self.closed(emit(Generator(root, load_bindings(roots, CLASSES), CLASSES).run(), 't.dts'))[1][0]
        self.assertEqual(with_bindings(early, image), ({('p', 3): 'n0'}, {('p', 3): None}))

    def test_dma_channels(self):
        """KW_DT_DMA_SLOTS: what KW_CFG_DMA_CHANNELS has to reach."""
        def slots(uart, *parts, **kw):
            return re.findall(r'#define KW_DT_DMA_SLOTS (\d+)\n', generate(('', uart, ' '.join(parts)), **kw)[1]['devicetree_generated.h'])
        mmc = MMC % 'dmas = <&dma0 2 6>; dma-names = "rx-tx";'
        self.assertEqual(slots(''), ['0'])
        self.assertEqual(slots('', DMA % '', mmc), ['3'])
        self.assertEqual(slots('dmas = <&dma0 6 2>, <&dma0 0 2>;', DMA % '', mmc), ['7'])      # one request line may serve two channels
            # 요청 라인 하나로 채널 두 개를 처리할 수 있다.
        off = mmc.replace('dmas =', 'status = "disabled"; dmas =')
        self.assertEqual(slots('dmas = <&dma0 2 2>;', DMA % '', off), ['3'])                   # a disabled node is no user
            # 비활성 노드는 사용자로 세지 않는다.
        second = (DMA % '').replace('dma0:', 'dma1:').replace('40007000', '4000d000').replace('interrupts = <7 1>', 'interrupts = <13 1>')
        self.assertEqual(slots('dmas = <&dma1 2 2>;', DMA % '', second, mmc), ['3'])           # the same number of another controller
            # 다른 컨트롤러에 속한 같은 번호

    def test_system_timer(self):
        h = generate(('chosen { kw,system-timer = &t; };', '', TIMER % 'kw,always-on;'))[1]['devicetree_generated.h']
        self.assertIn('#define KW_DT_SYSTEM_TIMER (&kw_dev_t)', h)

    def test_devices_beside_the_memories(self):
        """A device may touch a memory, and it may lie in the ROM: a flash controller shows the code of the image there."""
        at = lambda a, s: WDT.replace('40008000 0x1000', '%x 0x%x' % (a, s)).replace('@40008000', '@%x' % a) % 'clocks = <&clkc 8>;'
        for a, s in ((0x1ffff000, 0x1000), (0x20008000, 0x1000)):
            self.assertIsNone(board_message((DATA, '', at(a, s))))
        self.assertIsNone(board_message((DATA.replace('data-ram', 'rom'), '', at(0x20000000, 0x100))))
        more = {'none/quiet': {"compatible": "acme,quiet", "driver": "quiet", "ignore": ["clock-names"], "fields": [{"name": "res", "type": "res"}]}}
        quiet = 'q@50000000 { compatible = "acme,quiet"; reg = <0x50000000 4>; clocks = <&clkc 1>, <&clkc 2>; clock-names = "a", "b"; };'
        self.assertIsNone(board_message(('', '', quiet), more=more))        # a binding can say that it knows of the others
            # 바인딩이 다른 항목도 인식한다고 지정할 수 있다.

    def test_empty_rows(self):
        rows = 'g@2 { reg = <2>; kw,bit = <6>; clocks = <&clkc 9>; }; g@0 { reg = <0>; kw,bit = <5>; }; g@3 { reg = <3>; kw,bit = <7>; status = "disabled"; };'
        c = generate(('', '', SPARSE % rows))[1]['devicetree_generated.c']
        table = c[c.index('static const struct tst_sparse_rows_row sp_rows[3]'):]
        self.assertEqual([re.sub(r' +', ' ', x) for x in table.split('\n')[1:4]], [
            ' { .parent = { NULL, 0u }, .used = 1u, .bit = 5u }, /* g@0 */', ' { 0 }, /* no row 1 */',
            ' { .parent = { &kw_dev_clkc, 9u }, .used = 1u, .bit = 6u }, /* g@2 */'])
        self.assertIn('.nrows = 3u,', c)

    def test_numbers_of_every_source(self):
        """Values and ends of the ranges; what is absent gives the default of the binding or nothing."""
        many = {'none/many': {"compatible": "acme,many", "driver": "many", "fields": [
            {"name": "res", "type": "res", "clock": None}, {"name": "fifo", "type": "addr", "reg": "fifo", "optional": True},
            {"name": "irq_clk", "type": "clk", "clock": "irq", "optional": True},
            {"name": "base", "type": "u32", "reg": 0}, {"name": "size", "type": "u32", "reg": 0, "part": "size"},
            {"name": "far", "type": "u32", "reg": 7, "default": 1}, {"name": "low", "type": "i8", "prop": "acme,low"},
            {"name": "ms", "type": "u16", "prop": "acme,seconds", "scale": 1000},
            {"name": "mode", "type": "u8", "prop": "acme,mode", "map": [["slow", "SLOW"], ["fast", "FAST"]], "default": "slow"},
            {"name": "speed", "type": "u8", "prop": "acme,speed", "map": [["slow", "SLOW"], ["fast", "FAST"]], "default": "slow"}]}}
        node = ('many: many@50000000 { compatible = "acme,many"; reg = <0x50000000 0x20>%s; %s acme,low = <(-128)>; acme,seconds = <65>;'
                ' acme,speed = "fast"; };')

        def make(text):
            root = 'aliases { zz = &uart0; con = "zz"; none = &off; };'
            return with_bindings(many, lambda roots: generate((root, '', text + ' off: ' + WDT % 'status = "disabled";'),
                                                              bindings=load_bindings(roots, CLASSES)))

        def values(text):
            c = make(text)[1]['devicetree_generated.c']
            # One alias may name another. Both entries must resolve to the UART's registry index.
            # 한 별칭이 다른 별칭을 가리켜도 둘 다 UART의 장치 목록 인덱스를 사용해야 한다.
            self.assertIn('kw_devnames[KW_DT_NUM_DEVNAMES] = {\n    "con",\n    "zz",\n};', c)
            devices = c[c.index('kw_devices[KW_DT_NUM_DEVICES] = {'):c.index('kw_dev_class[')]
            uart = re.findall(r'^    &kw_dev_(\w+),', devices, re.M).index('uart0')
            self.assertIn('kw_devname_index[KW_DT_NUM_DEVNAMES] = {\n    %d, %d,\n};' % (uart, uart), c)
            return dict(re.findall(r'\.(\w+) = (.*?),(?: +/\*.*)?\n', c[c.index('many_cfg = {'):c.index('many_state')]))
        self.assertEqual(values(node % ('', '')), {
            'res': '{ .base = 0x50000000u, .clk = { NULL, 0u } }', 'fifo': '0u', 'irq_clk': '{ NULL, 0u }', 'base': '0x50000000u',
            'size': '0x00000020u', 'far': '1u', 'low': '-128', 'ms': '65000u', 'mode': 'MANY_MODE_SLOW', 'speed': 'MANY_SPEED_FAST'})
        self.assertEqual(values(node % (', <0x50001000 4>', 'reg-names = "regs", "fifo";'))['fifo'], '0x50001000u')
        for low, ok in ((127, True), (128, False), ('(-129)', False)):
            r = make(node.replace('(-128)', str(low)) % ('', ''))
            self.assertEqual(not isinstance(r, str), ok, (low, r))

    def test_by_compatible(self):
        """One driver, two variants of an IP: the number follows from the string that selected the binding."""
        pl08x = _b(compatible=["acme,dma8", "acme,dma2"], driver="acme_dma", **{"class": "dma", "fields": [
            {"name": "res", "type": "res"}, {"name": "channels", "type": "u8", "by-compatible": {"acme,dma8": 8, "acme,dma2": 2}},
            {"name": "rows", "type": "children", "fields": [{"name": "n", "type": "u8", "by-compatible": {"acme,dma8": 1, "acme,dma2": 0}}]}]})
        board = ('dma0: dma@40007000 { compatible = "acme,dma2", "acme,dma8"; reg = <0x40007000 0x1000>; clocks = <&clkc 7>; r { }; };'
                 'dma1: dma@40008000 { compatible = "acme,new", "acme,dma8"; reg = <0x40008000 0x1000>; clocks = <&clkc 8>; };')

        def run(roots):
            bindings = load_bindings(roots, CLASSES)
            self.assertIn('uint8_t channels;                   /* by compatible: "acme,dma8" 8, "acme,dma2" 2',
                          emit_dtcfg(bindings['acme,dma2']))
            return generate(('', '', board), bindings=bindings)[1]['devicetree_generated.c'], bindings['acme,dma2']['_id']
        c, number = with_bindings({'dma/acme_dma': pl08x}, run)
        self.assertEqual(re.findall(r'\.channels = (\w+)', c), ['2u', '8u'])
        self.assertEqual(re.findall(r'\{ \.n = (\w+) }', c), ['0u'])
        pl08x['compatible'].append('acme,dma4')                     # a further variant is no other layout
            # 변형이 하나 더 있어도 배치는 같다.
        pl08x['fields'][1]['by-compatible']['acme,dma4'] = 4
        pl08x['fields'][2]['fields'][0]['by-compatible']['acme,dma4'] = 0
        self.assertEqual(with_bindings({'dma/acme_dma': pl08x}, run)[1], number)

    def test_levels_of_the_interrupt_controllers(self):
        rest = ' reg = <0xe000e100 0xc00>; interrupt-controller; #interrupt-cells = <%d>; '
        old = CTRL + '\n        interrupt-controller; #interrupt-cells = <2>; ' + BITS
        for new, bits, levels in (('compatible = "arm,v6m-nvic";' + rest % 2, 2, 4),
                                  ('compatible = "arm,v6m-nvic";' + rest % 2 + 'arm,num-irq-priority-bits = <2>;', 2, 4),
                                  ('compatible = "arm,v7m-nvic";' + rest % 1 + 'arm,num-irq-priority-bits = <4>;', 4, 16),
                                  ('compatible = "riscv,plic0";' + rest % 1 + 'riscv,ndev = <31>; riscv,max-priority = <7>;', None, 7),
                                  ('compatible = "x,plic", "sifive,plic-1.0.0";' + rest % 2 + 'riscv,max-priority = <31>;', None, 31),
                                  ('compatible = "kw,sim-intc";' + rest % 2 + 'arm,num-irq-priority-bits = <2>;', None, 4)):
            with self.subTest(new):
                one = '= <1>' in new.replace('max-priority', '')
                # a line without a priority: the least urgent level
                # 우선순위가 없는 라인은 가장 낮은 우선순위를 쓴다.
                gen, outs = generate(('', '', ''), swap=(old, new)) if not one else self.one_cell(old, new)
                facts = dict(re.findall(r'#define KW_DT_IRQ_(\w+) +(\S+)', outs['devicetree_facts.h']))
                self.assertEqual(facts.get('PRIO_BITS'), None if bits is None else str(bits))
                self.assertEqual(facts['PRIO_LEVELS'], str(levels))
                self.assertEqual(facts['PRIO_MIN'], str(levels - 1) if one else '2')
                self.assertIn('kw_irq_prio[KW_DT_NUM_IRQS] = { 0, %s };' % facts['PRIO_MIN'], outs['devicetree_generated.c'])

    def one_cell(self, old, new):
        text = (BOARD % ('', '', '')).replace(old, new).replace('interrupts = <1 2>', 'interrupts = <1>')
        gen = Generator(parse_text(HEAD + text, 't.dts'), BINDINGS, CLASSES).run()
        return gen, emit(gen, 't.dts')

    def test_priority_default(self):
        text = I2C.replace('interrupts = <3 2>', 'interrupts = <3>')
        one = ('#interrupt-cells = <2>;', '#interrupt-cells = <1>;')
        board = BOARD.replace('interrupts = <1 2>', 'interrupts = <1>').replace(*one) % ('', '', text % '')
        gen = Generator(parse_text(HEAD + board, 't.dts'), BINDINGS, CLASSES, irq_prio_default=5).run()
        self.assertIn('kw_irq_prio[KW_DT_NUM_IRQS] = { 0, 5, 0, 5 };', emit(gen, 't.dts')['devicetree_generated.c'])

    def test_line_of_hardware_without_a_driver(self):
        """Counted, in the table without a device, and named in the facts for the code of the chip."""
        outs = generate(('', '', GPIO + IPI % 'interrupts = <31 7>;'))[1]
        facts = dict(re.findall(r'#define KW_DT_(\w+) +(\S+)', outs['devicetree_facts.h']))
        self.assertEqual({k: facts[k] for k in ('NUM_IRQS', 'NUM_HW_IRQS', 'GPIO_IRQ', 'GPIO_IRQ_PRIO', 'GPIO_REG_BASE', 'IPI_IRQ')},
                         {'NUM_IRQS': '13', 'NUM_HW_IRQS': '1', 'GPIO_IRQ': '12', 'GPIO_IRQ_PRIO': '2', 'GPIO_REG_BASE': '0x4000c000', 'IPI_IRQ': '31'})
        self.assertRegex(outs['devicetree_generated.c'], r'NULL, +/\* 12 \*/\n};')
        self.assertIn('/soc/gpio@4000c000', outs['devicetree_report.txt'])

    def test_line_of_the_triggers(self):
        """In the table and among the priorities like others, but the chip needs no kw_soc_irq() for it."""
        node = 'trig_soft: trig-soft { compatible = "kw,trig-soft"; interrupts = <14 %d>; };'
        for more, count in ('', '0'), (GPIO, '1'):
            outs = generate(('', '', more + node % 7 + IPI % 'interrupts = <31 7>;'))[1]
            facts = dict(re.findall(r'#define KW_DT_(\w+) +(\S+)', outs['devicetree_facts.h']))
            self.assertEqual({k: facts[k] for k in ('NUM_IRQS', 'NUM_HW_IRQS', 'TRIG_SOFT_IRQ', 'TRIG_SOFT_IRQ_PRIO', 'IRQ_DEV_LEVELS')},
                             {'NUM_IRQS': '15', 'NUM_HW_IRQS': count, 'TRIG_SOFT_IRQ': '14', 'TRIG_SOFT_IRQ_PRIO': '7', 'IRQ_DEV_LEVELS': '2'})
            self.assertRegex(outs['devicetree_generated.c'], r'NULL, +/\* 14 \*/\n};')
        with self.assertRaisesRegex(DtError, 'less urgent than the inter-processor'):
            generate(('', '', node % 7 + IPI % 'interrupts = <31 6>;'))

    def test_class_membership_size(self):
        """Only large classes share a registry walk. Smaller classes still use direct comparisons."""
        def render(count):
            extra = extra_clocks(count - 1)
            out = generate(('', '', extra))[1]
            return out['devicetree_generated.h'], out['devicetree_generated.c']

        small, code = render(6)
        self.assertNotIn('kw_dt_has_class', small + code)
        for count in (7, 253):   # one more device, the UART
            header, code = render(count)
            self.assertIn('kw_dt_has_class((d), KW_CLASS_CLOCK)', header)
            self.assertIn('#define KW_DT_IS_SERIAL(d) ((d) == &kw_dev_uart0)', header)
            self.assertEqual(code.count('int kw_dt_has_class('), 1)

    def test_devices_of_a_class(self):
        def counts(**kw):
            h = generate(('chosen { stdout-path = &uart0; };', '', I2C % '' + DMA % ''), **kw)[1]['devicetree_generated.h']
            return dict(re.findall(r'#define KW_DT_CLASS_(\w+) +(\d+)', h))
        full = counts(modules=['pl080'])                                # a device that waits for its driver counts
            # 드라이버를 기다리는 장치도 센다.
        self.assertEqual(sorted(full), sorted(c.upper() for c in CLASSES))
        self.assertEqual({k for k, v in full.items() if v == '1'}, {'CLOCK', 'SERIAL', 'I2C', 'DMA'})
        gen = Generator(parse_files([]), BINDINGS, CLASSES).run()
        h = emit(gen, 'no board file')['devicetree_generated.h']
        self.assertEqual(set(re.findall(r'#define KW_DT_CLASS_\w+ +(\d+)', h)), {'0'})
        # every number that a header or a class core asks for exists, and nothing names a device
        # 헤더나 클래스 코어에서 요구하는 번호는 모두 있고 장치를 지정하는 것은 없다.
        self.assertEqual(set(re.findall(r'#define KW_DT_(NUM_\w+|DMA_SLOTS|HAS_DEV_CFLAGS) +(\d+)\n', h)), {
            (n, '0') for n in ('NUM_DEVICES', 'NUM_EARLY_DEVICES', 'NUM_DEPS', 'NUM_DEVNAMES', 'NUM_UNBOUND', 'NUM_PARTITIONS', 'NUM_GUARDS',
                               'NUM_STORAGE', 'DMA_SLOTS', 'HAS_DEV_CFLAGS')})
        self.assertNotRegex(h, 'extern|KW_DT_CONSOLE|KW_DT_SYSTEM_TIMER')

    def test_a_firmware_without_the_driver_model(self):
        """It keeps the plain numbers of the board: nothing that needs kw/device.h stands outside of the condition."""
        outs = generate(('chosen { stdout-path = &uart0; };', '', SPI % A))[1]
        c, h = outs['devicetree_generated.c'], outs['devicetree_generated.h']
        code = [x for x in c.split('\n') if x and not x.startswith(('/*', ' *'))]
        self.assertEqual(code[:2] + code[-1:], ['#include "devicetree_generated.h"', '#if KW_CFG_DRIVER_MODEL', '#endif /* KW_CFG_DRIVER_MODEL */'])
        outside = h[:h.index('#if KW_CFG_DRIVER_MODEL\n')] + h[h.index('#endif /* KW_CFG_DRIVER_MODEL */'):]
        self.assertEqual(re.findall(r'#include (.*)', outside), ['"devicetree_facts.h"', '<kw/class.h>'])
        self.assertNotIn('kw_', outside)
        self.assertEqual(sorted(re.findall(r'#define KW_DT_(\w+)', outside)), [
            'CLKC_REG_BASE', 'CLKC_REG_SIZE', 'SPI0_REG_BASE', 'SPI0_REG_SIZE', 'UART0_IRQ', 'UART0_REG_BASE', 'UART0_REG_SIZE'])

    def test_data_of_a_loadable_driver_is_aligned(self):
        spmi = 'sp: spmi@40009000 { compatible = "kw,placeholder-spmi"; reg = <0x40009000 0x1000>; interrupts = <9 2>; clocks = <&clkc 9>; };'
        c = generate(('', '', spmi), modules=['xspmi'])[1]['devicetree_generated.c']
        self.assertIn('static uintptr_t sp_data[KW_DT_DATA_WORDS_XSPMI] __attribute__((aligned(KW_DEV_DATA_ALIGN)));', c)

    def test_a_synthetic_device_may_be_the_console(self):
        parts = ('chosen { stdout-path = &t; };', '', 't: t { compatible = "kw,test-any"; interrupts = <5 2>; };')
        gen, _ = generate(parts)
        self.assertEqual([d.ident for d in gen.devices if d.early], ['t'])

    def test_a_disabled_node_without_compatible_is_reported(self):
        gen, outs = generate(('', '', 'x { status = "disabled"; };'))
        self.assertIn(['/soc/x', 'status = "disabled"'], json.loads(outs['devicetree_generated.json'])['left_out'])


class Bindings(unittest.TestCase):
    def test_id_function(self):
        self.assertEqual(id32(b''), 0x42C4B0E3)         # SHA-256 of nothing: e3 b0 c4 42 ...
                                                        # 빈 입력의 SHA-256은 e3 b0 c4 42 ...다.
        self.assertEqual(id32(b'abc'), 0xBF1678BA)      # ba 78 16 bf ... (FIPS 180-2 example)
                                                        # ba 78 16 bf ... 값은 FIPS 180-2의 예제다.
        b = BINDINGS['snps,dw-mshc']
        self.assertEqual(b['_id'], id32(b'kwdev\0' + id_text(b).encode()))

    def test_ids_follow_the_layout(self):
        row = lambda typ: [{"name": "t", "type": "children", "fields": [{"name": "a", "type": typ, "const": 1}]}]
        variants = [[{"name": "a", "type": "u8", "const": 1}, {"name": "b", "type": "u8", "const": 2}],
                    [{"name": "b", "type": "u8", "const": 2}, {"name": "a", "type": "u8", "const": 1}],
                    [{"name": "a", "type": "u16", "const": 1}, {"name": "b", "type": "u8", "const": 2}], row("u8"), row("u16")]
        ids = [with_bindings({'serial/thing': _b(fields=f)}, lambda roots: load_bindings(roots, CLASSES)['acme,thing']['_id']) for f in variants]
        self.assertEqual(len(set(ids)), 5)      # member order, member type and the type of a row member each change the id
                                                # 멤버 순서, 멤버 타입, 행 멤버의 타입은 각각 ID에 영향을 준다.

    def test_the_id_of_the_specification(self):
        """The text that the id is made of is binary interface: this binding has the id 0x2309b155 with text version kwdt2."""
        b = {"compatible": "snps,dw-mshc", "driver": "dw_mshc", "class": "mmc", "fields": [
            {"name": "res", "type": "res", "clock": "biu"}, {"name": "clk_ciu", "type": "clk", "clock": "ciu"},
            {"name": "dma", "type": "dev", "phandles": "dmas", "entry": "rx-tx", "class": "dma", "optional": True},
            {"name": "max_hz", "type": "u32", "prop": "max-frequency"}, {"name": "fifo_depth", "type": "u16", "prop": "fifo-depth"},
            {"name": "dma_req", "type": "u8", "phandles": "dmas", "entry": "rx-tx", "cell": 0},
            {"name": "bus_width", "type": "u8", "prop": "bus-width"},
            {"name": "flags", "type": "flags", "width": "u8", "bits": [["non-removable", "NONREMOVABLE"], ["cap-mmc-highspeed", "HS"]]}]}
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, 'mmc'))
            with open(os.path.join(d, 'mmc', 'dw_mshc.json'), 'w', encoding='utf-8') as f:
                json.dump(b, f)
            self.assertEqual(load_bindings([d], CLASSES)['snps,dw-mshc']['_id'], 0x2309B155)

    def test_ids_that_cannot_be_used(self):
        for value, pattern in ((0, 'the id of driver "thing2?" is 0: change one field name'),
                               (5, 'drivers "thing" and "thing2" both give 0x00000005: change one field name')):
            def run(roots):
                with mock.patch('kwdt.binding.id32', return_value=value), self.assertRaisesRegex(DtError, pattern):
                    load_bindings(roots[-1:], CLASSES)
            with_bindings({'serial/thing': _b(), 'serial/thing2': _b(compatible="acme,thing2", driver="thing2")}, run)

    def test_no_padding_between_members(self):
        size = {'uint32_t': 4, 'int32_t': 4, 'uint16_t': 2, 'int16_t': 2, 'uint8_t': 1, 'int8_t': 1}
        for b in {id(b): b for b in BINDINGS.values() if b['driver']}.values():
            for members in [b['_members']] + [m['_row'] for m in b['_members'] if m['_kind'] == 'children']:
                sizes = [size.get(m['_ctype'], 8) for m in members]
                self.assertEqual(sizes, sorted(sizes, reverse=True), b['driver'])
            header = emit_dtcfg(b)
            self.assertIn('extern const struct kw_driver kw_drv_%s;\n' % b['driver'], header)
            table = re.findall(r'^extern const struct (\w+) (\w+_api);$', header, re.M)       # what a class none has not
                # none 클래스에는 없는 항목
            self.assertEqual(table, [] if b['class'] == 'none' else [('kw_%s_ops' % b['class'], b['driver'] + '_api')])

    def test_output_is_deterministic(self):
        self.assertEqual(generate(('', '', I2C % ''))[1], generate(('', '', I2C % ''))[1])

    def test_write_if_changed(self):
        d = tempfile.mkdtemp()
        try:
            p = os.path.join(d, 'x.h')
            self.assertTrue(write_if_changed(p, 'a\n'))
            t = os.stat(p).st_mtime_ns
            self.assertFalse(write_if_changed(p, 'a\n'))
            self.assertEqual(os.stat(p).st_mtime_ns, t)
            self.assertTrue(write_if_changed(p, 'b\n'))
            self.assertEqual(os.listdir(d), ['x.h'])    # no temporary file is left
                                                        # 임시 파일이 남지 않는다.
        finally:
            shutil.rmtree(d)


if __name__ == '__main__':
    if '--list' in sys.argv:
        print('\n\n'.join(listing()))
    else:
        unittest.main()
