# Code that architectures share: atomic operations made of plain accesses, the two guards, the start of the other cores.
# Every firmware and host image with a kernel lists it.
# image.ld.in needs no rule: kw_add_image() preprocesses it.
# 아키텍처가 공유하는 코드다. 일반 접근으로 만든 원자 연산, 두 가드, 다른 코어의 시작을 포함한다. 커널을 쓰는 모든 펌웨어와 호스트
# 이미지에 넣는다. image.ld.in은 kw_add_image()가 전처리하므로 별도 규칙이 필요 없다.
kw_component(arch_common
  SOURCES kw_atomic_emul.c kw_smp_start.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SWLOCK   kw_swlock.c
  SOURCES_IF KW_CFG_ATOMIC_BACKEND=KW_ATOMIC_SYNCLOCK kw_synclock.c)
