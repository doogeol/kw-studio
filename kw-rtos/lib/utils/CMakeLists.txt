# Small routines that need neither kernel nor chip; one component each. The exception is print: formatted text to a serial
# device needs fmt, and the serial class, which comes with the devicetree of the board.
# 커널이나 칩이 필요 없는 작은 함수들로 각각 별도 컴포넌트다. 예외인 print는 서식 있는 텍스트를 직렬 장치에 출력하므로 fmt와 보드
# devicetree를 따라오는 serial 클래스가 필요하다.
kw_component(crc SOURCES kw_crc.c)
# Lines for programs, checked with crc.
# 프로그램용 행으로 crc로 검사한다.
kw_component(mline SOURCES kw_mline.c)
kw_component(fmt SOURCES kw_fmt.c)
kw_component(err SOURCES kw_err.c)
kw_component(print SOURCES kw_print.c)
