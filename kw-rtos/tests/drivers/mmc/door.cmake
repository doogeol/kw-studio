# The door of the eMMC commands and the check of the host driver behind it, on the three hosts. The controls take out one layer of
# kw/guard.h, or one clause of the door that no layer stands for; the test has to notice, and without a layer something has to get
# through: nobody else stands behind the door.
# 세 호스트에서 eMMC 명령 진입점과 그 뒤의 호스트 드라이버 검사를 시험한다. 대조군은 kw/guard.h의 한 단계 또는 어느 단계에도
# 속하지 않는 진입점 조건 하나를 뺀다. 테스트가 이를 감지해야 한다. 진입점 뒤에 다른 검사자가 없으므로 한 단계를 빼면 무언가는
# 통과해야 한다.
include(${KW_ROOT}/tests/harness/guard_controls.inc)
include(${KW_ROOT}/tests/drivers/planted.inc)
set(dir ${CMAKE_CURRENT_SOURCE_DIR})
set(models ${KW_ROOT}/tests/models)
set(options KW_CFG_EMMC_CACHE=1 KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_RELIABLE=1 KW_CFG_EMMC_SLEEP=1 KW_CFG_EMMC_POWER_OFF_NOTIFY=1
    KW_CFG_EMMC_BOOT_WP=1)
set(common test_mmc_door.c mmc_fixture.c ${models}/emmc_card_model.c ${KW_TEST_STUB_KERNEL})
set(part COMPONENTS arch soc storage DTS full)
set(on CONFIG KW_CFG_EMMC=1 KW_CFG_STORAGE=1)
set(fake VARIANTS c01 SOURCES ${common} fake_fixture.c ${part} DT_OVERLAYS ${dir}/fake.overlay.dts ${on})
set(dw VARIANTS c01 SOURCES ${common} dw_suites.c mmc_shell.c ${models}/dw_mshc_model.c ${models}/kw_regfile.c ${part}
    DT_OVERLAYS ${dir}/dw.overlay.dts ${dir}/dw_suites.overlay.dts ${on})
set(sdhci VARIANTS c01 SOURCES ${common} sdhci_suites.c mmc_shell.c ${models}/dwcmshc_model.c ${models}/clk_reg_model.c ${part}
    DT_OVERLAYS ${dir}/sdhci.overlay.dts ${dir}/sdhci_suites.overlay.dts ${on})

# Behind kw_add_host_test(): for the sources of the test alone.
# kw_add_host_test() 뒤에 테스트 소스에만 적용한다.
function(mmc_door_area area)
  target_include_directories(t_${area}_c01 PRIVATE ${KW_ROOT}/tests/drivers/block)
  target_compile_definitions(t_${area}_c01 PRIVATE MMC_STAND_IN=1 MMC_DOOR=1)
endfunction()
foreach(host fake dw sdhci)
  kw_add_host_test(drv_mmc_door_${host} ${${host}})
  kw_add_host_test(drv_mmc_door_${host}_options ${${host}} ${options})
  mmc_door_area(drv_mmc_door_${host})
  mmc_door_area(drv_mmc_door_${host}_options)
endforeach()
kw_add_host_test(drv_mmc_door_small ${fake} KW_CFG_EMMC_ERASE=1 KW_CFG_STORAGE_GUARD=1)
kw_add_host_test(drv_mmc_door_no_latch ${fake} KW_CFG_EMMC_ERASE=1 KW_CFG_STORAGE_GUARD_LATCH=0)
mmc_door_area(drv_mmc_door_small)
mmc_door_area(drv_mmc_door_no_latch)

set(layers MMC_OWNER MMC_CMD MMC_WIRE MMC_PASS MMC_LIFE)
kw_guard_controls(drv_mmc_door_fake ALONE ${layers} TEST ${fake} KW_CFG_EMMC_ERASE=1)
foreach(layer ${layers})
  string(TOLOWER ${layer} layer)
  mmc_door_area(drv_mmc_door_fake_no_${layer}_control)
endforeach()
# The two controllers: each has the check in front of its registers.
# 두 컨트롤러 모두 레지스터 접근 전에 검사한다.
foreach(host dw sdhci)
  kw_guard_controls(drv_mmc_door_${host} ALONE MMC_PASS MMC_LIFE TEST ${${host}})
  mmc_door_area(drv_mmc_door_${host}_no_mmc_pass_control)
  mmc_door_area(drv_mmc_door_${host}_no_mmc_life_control)
endforeach()

# mmc_door_defect(<name> <host> <source> <good> <bad>): the area of <host> with a planted defect.
# mmc_door_defect(<name> <host> <source> <good> <bad>)는 <host>의 영역에 결함을 넣는다.
function(mmc_door_defect name host source good bad)
  set(area drv_mmc_door_${name}_control)
  kw_add_host_test(${area} ${${host}} KW_CFG_EMMC_ERASE=1 KW_CFG_EMMC_CACHE=1 EXPECT FAIL)
  mmc_door_area(${area})
  kw_planted_defect(host_${area}_c01 ${source} "${good}" "${bad}")
endfunction()
set(core drivers/mmc/mmc_core.c)
# The pass stays open; it is good for more than one operation; it is anybody's; a handler has that of the thread that it has interrupted.
# 허가가 열린 채 남거나, 여러 연산에 유효하거나, 누구나 쓸 수 있거나, 핸들러가 자신이 중단한 스레드의 허가를 갖는 경우다.
mmc_door_defect(open fake ${core} "    d->pass = 0u;\n" "    (void)d;\n")
mmc_door_defect(twice fake ${core} "            mmc_doors[row].pass = 0u;\n" "            kw_barrier();\n")
mmc_door_defect(thread fake ${core} "return (uint32_t)(uintptr_t)me ^ " "return (uint32_t)(me == NULL) ^ ")
mmc_door_defect(handler fake ${core} " && !kw_is_in_isr()" "")
mmc_door_defect(handler_door fake ${core} "!kw_is_in_isr() && h->lock.nest" "h->lock.nest")
# What the door notes of the wire: the end of a count, of an erase, of a selection; a reset; no power.
# 진입점이 전송 내용에서 기록하는 개수, 지우기, 선택의 종료와 리셋 및 전원 없음
mmc_door_defect(count fake ${core} "    d->count = 0u;\n    if (opcode != 13u)" "    if (opcode != 13u)")
mmc_door_defect(ends fake ${core} "    if (opcode != 13u)\n        d->ends = 0u;\n" "")
mmc_door_defect(selection fake ${core} "    if (opcode == 0u || (opcode == 6u" "    if (opcode == 0u || (opcode == 64u")
mmc_door_defect(reset fake ${core} "    d->area = MMC_AREA_UNSURE;\n    mmc_open(d, me);\n    r = ops->hw_reset(host);" "    mmc_open(d, me);\n    r = ops->hw_reset(host);")
mmc_door_defect(power fake ${core} "    if (ios->power == KW_MMC_POWER_OFF)\n        d->area = MMC_AREA_UNSURE;\n" "")
mmc_door_defect(probe fake ${core} "    if (row < MMC_ROWS)\n        mmc_doors[row] = (struct mmc_door){ .area = MMC_AREA_UNSURE };\n" "    (void)row;\n")
# Clauses of the rules: two selections that add up; the end of an erase; the broken seal; policy and latch.
# 규칙의 세부 조건은 누적되는 선택 두 번, 지우기 끝, 봉인 손상, 정책과 래치다.
mmc_door_defect(rpmb fake ${core} "access == SET_BITS && d->area != 0u" "access == SET_BITS && d == NULL")
mmc_door_defect(order fake ${core} "(req->opcode != 36u || d->from <= block) &&" "")
mmc_door_defect(seal fake ${core} "kw_seal_ok(top) && kw_span_ok(block, n, top->v)" "kw_span_ok(block, n, top->v)")
mmc_door_defect(span fake ${core} "kw_seal_ok(top) && kw_span_ok(block, n, top->v)" "kw_seal_ok(top)")
mmc_door_defect(policy fake ${core} "? kw_guard_write(host, d->area, block, n) : KW_EGUARD" "? KW_OK : KW_EGUARD")
mmc_door_defect(latch fake ${core} "KW_GUARD_CHECK(LATCH, !kw_guard_latched())" "KW_GUARD_CHECK(LATCH, 1)")
# Each operation of each controller.
# 각 컨트롤러의 모든 연산
foreach(op "request" "ios" "reset")
  set(what_request "req->opcode")
  set(what_ios "KW_MMC_PASS_IOS")
  set(what_reset "KW_MMC_PASS_RESET")
  mmc_door_defect(dw_${op} dw drivers/mmc/dw_mshc.c "kw_mmc_pass(dev, ${what_${op}})" "KW_OK")
  mmc_door_defect(sdhci_${op} sdhci drivers/mmc/dwcmshc.c "kw_mmc_pass(dev, ${what_${op}})" "KW_OK")
endforeach()
# The start of each controller, and the end of any: whoever calls it.
# 각 컨트롤러의 시작과 임의 컨트롤러의 종료를 누가 호출하는지 확인한다.
mmc_door_defect(dw_probe dw drivers/mmc/dw_mshc.c "kw_mmc_life(dev, KW_MMC_LIFE_START) != KW_OK" "dev == NULL")
mmc_door_defect(dw_resume dw drivers/mmc/dw_mshc.c "int r = kw_mmc_life(dev, KW_MMC_LIFE_START);" "int r = KW_OK;")
mmc_door_defect(sdhci_probe sdhci drivers/mmc/dwcmshc.c "kw_mmc_life(dev, KW_MMC_LIFE_START) != KW_OK" "dev == NULL")
mmc_door_defect(sdhci_resume sdhci drivers/mmc/dwcmshc.c "int r = kw_mmc_life(dev, KW_MMC_LIFE_START);" "int r = KW_OK;")
mmc_door_defect(attach fake drivers/../subsys/emmc/kw_emmc.c "int r = kw_mmc_life(dev, KW_MMC_LIFE_START);" "int r = KW_OK;")
mmc_door_defect(detach dw drivers/../subsys/emmc/kw_emmc.c "int r = kw_mmc_life(dev, KW_MMC_LIFE_STOP);" "int r = KW_OK;")
foreach(end attach detach)                              # the copy of the source stands beside another directory than its header
                                                        # 소스 복사본과 헤더가 있는 디렉터리가 서로 다르다.
  target_include_directories(host_drv_mmc_door_${end}_control_c01.normal PRIVATE ${KW_ROOT}/subsys/emmc)
endforeach()
mmc_door_defect(copy dw ${core} "mmc_row(host) < MMC_ROWS && (kw_dev_state(host)" "(kw_dev_state(host)")
