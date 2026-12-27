/* What scripts/kwcheck.py port-probe writes into probe.c: one function per item of the porting contract that this image
 * needs. The table keeps them in the image, so that the linker looks for every function of the port.
 * scripts/kwcheck.py port-probe가 probe.c에 쓰는 내용이다. 이 이미지에 필요한 포팅 규약 항목마다 함수를 하나씩 만든다.
 * 테이블이 함수를 이미지에 남겨 링커가 모든 포트 함수를 찾게 한다. */
#ifndef PORT_PROBE_H
#define PORT_PROBE_H

/* One function per item, and one that leaves numbers for the checker. Never call them: one of them resets the chip.
 * 항목당 함수 하나와 검사기에 수치를 남기는 함수 하나다. 칩을 리셋하는 함수가 있으니 절대 호출하지 않는다. */
extern void (*const kw_port_uses[])(void);
extern const unsigned kw_port_use_count;

#endif /* PORT_PROBE_H / PORT_PROBE_H 헤더 가드 */
