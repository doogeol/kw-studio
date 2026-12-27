/* PLACEHOLDER reference board "ref_m0": the hook functions this board implements, for C only. It has none.
 *
 * A hook exists only if it is named here by a macro of its own name: board_id() and board_medium() for a board that reads
 * them from a strap, board_fail_signal() for a LED or a pin; include/kw/bl1.h says what each has to do and gives the others
 * their defaults. A derived board without a kw_board.h of its own uses this file.
 * 가상 참조 보드 "ref_m0"이 구현하는 C 전용 훅 함수 목록이다. 이 보드에는 없다. 같은 이름의 매크로로 여기서 지정한 훅만
 * 존재한다. 스트랩에서 값을 읽는 보드는 board_id()와 board_medium()을, LED나 핀에는 board_fail_signal()을 쓴다.
 * include/kw/bl1.h가 각 훅의 역할을 설명하고 나머지에 기본값을 준다. 자체 kw_board.h가 없는 파생 보드는 이 파일을 쓴다. */
#ifndef KW_BOARD_REF_M0_H
#define KW_BOARD_REF_M0_H
#endif
