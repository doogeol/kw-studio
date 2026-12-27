# The last check before an address leaves for a storage device (kw/guard.h). No list has to name it: kw_add_objects() adds it to
# every set with the component fs or storage or with a device of class flash, block, mmc or dma.
# 저장 장치에 주소를 보내기 직전의 마지막 검사다(kw/guard.h). 목록에 지정할 필요 없이 kw_add_objects()가 fs나 storage 컴포넌트
# 또는 flash, block, mmc, dma 클래스의 장치가 있는 모든 집합에 추가한다.
kw_component(guard SOURCES kw_guard.c kw_guard_area.c)
