/* Shared by the files of drivers/core. Of the others only two class cores use it: "timer" for kw_dev_hold_mark(), "serial"
 * for kw_core_lines_off() and kw_core_line_pend().
 * drivers/core 파일들이 공유한다. 그 밖에는 "timer" 클래스 코어가 kw_dev_hold_mark()를, "serial" 클래스 코어가
 * kw_core_lines_off()와 kw_core_line_pend()를 쓰는 경우만 있다. */
#ifndef KW_CORE_H
#define KW_CORE_H

#include <kw/kw.h>
#include <kw/device.h>

/* Protects the refs and flags bytes of every device, the step of a loadable
 * driver's devices to STOPPING, core_busy and the list of the references that
 * modules hold. Held for a few instructions; never across a callback.
 * 모든 장치의 refs와 flags 바이트, 동적 로드 드라이버의 장치를 STOPPING으로 옮기는 단계, core_busy, 모듈의 참조 목록을
 * 보호한다. 명령 몇 개 동안만 잡고 콜백을 호출할 때까지 유지하지 않는다. */
extern kw_spinlock_t kw_core_lock;

/* The interrupt lines of a device whose probe() or resume() has succeeded go
 * on. KW_OK, or the error of the interrupt controller for a line or a
 * priority it does not have; then no line of the device is on.
 * probe()나 resume()에 성공한 장치의 인터럽트 라인을 켠다. KW_OK 또는 컨트롤러에 없는 라인이나 우선순위에 대한 오류를
 * 반환한다. 오류면 해당 장치의 라인은 모두 꺼져 있다. */
int  kw_core_lines_on(const struct kw_device *dev);
/* The interrupt lines of a device go off: masked, no handler running any
 * more, then the flag. Nothing to do if they are off already. Thread or boot context.
 * 장치의 인터럽트 라인을 끈다. 먼저 마스킹하고 실행 중인 핸들러가 없어지면 플래그를 바꾼다. 이미 꺼져 있으면 할 일이 없다.
 * 스레드 또는 부팅 중에 호출한다. */
void kw_core_lines_off(const struct kw_device *dev);
/* Asks for one run of the handler of the device on the first of its lines (kw_arch_irq_pend()); if the lines are off, when
 * they go on. Nothing for a device without lines. Any context, also with a lock held.
 * 장치의 첫 번째 라인에서 핸들러가 한 번 실행되도록 요청한다(kw_arch_irq_pend()). 라인이 꺼져 있으면 켜질 때 실행한다. 라인이
 * 없는 장치에는 아무 일도 하지 않는다. 잠금을 잡은 상태를 포함해 어떤 문맥에서도 호출할 수 있다. */
void kw_core_line_pend(const struct kw_device *dev);

/* 1 if the device has an interrupt line, else 0. Any context.
 * 장치에 인터럽트 라인이 있으면 1, 아니면 0이다. 어떤 실행 문맥에서도 호출할 수 있다. */
int  kw_core_has_lines(const struct kw_device *dev);

#if KW_CFG_MODULES
/* For the functions of class "timer" that modules call to set an alarm: the
 * module that contains the address `caller`, any address inside it (the
 * callback of the alarm), must hold a reference on the device, which is
 * marked: kw_dev_cb_purge() then cancels the alarm of the device when the
 * module goes. KW_OK, or KW_ENOENT: the module holds none, or `caller` lies
 * in no module. Any context.
 * 모듈이 알람을 설정할 때 호출하는 "timer" 클래스 함수용이다. `caller` 주소(모듈 안의 임의 주소로 여기서는 알람 콜백 주소)가
 * 속한 모듈이 장치 참조를 보유해야 한다. 그 참조에 표시를 남겨 모듈이 사라질 때 kw_dev_cb_purge()가 이 장치의 알람을 취소한다.
 * 성공하면 KW_OK, 모듈에 참조가 없거나 `caller`가 어느 모듈에도 속하지 않으면 KW_ENOENT다. 어떤 실행 문맥에서도 호출할 수
 * 있다. */
int kw_dev_hold_mark(const struct kw_device *dev, const void *caller);

/* The module loader: address of the block of the module that contains `addr`,
 * at least 4-byte aligned, or NULL. It answers in every context and for a
 * module in every state, from before its init() until its block is freed.
 * 모듈 로더가 `addr`를 포함하는 모듈의 블록 주소(최소 4바이트 정렬) 또는 NULL을 반환한다. init() 전부터 블록 해제까지 모듈
 * 상태와 실행 문맥에 관계없이 응답한다. */
const void *kw_mod_base(const void *addr);
#endif

#endif /* KW_CORE_H / KW_CORE_H 헤더 가드 끝. */
