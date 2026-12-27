/* What the firmware modhost offers to its modules: a place where a driver module registers a device of the demo, and a
 * number that a program reports. A module includes this header and calls the functions by their names; the SDK of the
 * firmware has a copy of it.
 * 펌웨어 modhost가 모듈에 제공하는 기능이다. 드라이버 모듈이 데모 장치를 등록하는 곳과 프로그램이 보고하는 숫자가 있다. 모듈은
 * 이 헤더를 포함하고 함수 이름으로 호출한다. 펌웨어 SDK에 헤더 사본이 있다. */
#ifndef MODHOST_H
#define MODHOST_H

/* A device of the demo.
 * 데모용 장치 */
typedef struct demo_ops {
    const char *name;
    /* An operation of the device; `op` and `arg` mean what the module says.
     * 장치 동작 하나다. `op`와 `arg`의 의미는 모듈이 정한다. */
    int (*call)(int op, int arg);
} demo_ops_t;

/* Register the device; there is one at a time. `ops` must stay valid until it is unregistered. KW_OK, or KW_EBUSY: there is
 * one already. Thread context.
 * 장치를 한 번에 하나만 등록한다. 등록을 해제할 때까지 `ops`가 유효해야 한다. 성공하면 KW_OK, 이미 있으면 KW_EBUSY다. 스레드
 * 문맥에서 쓴다. */
int demo_dev_register(const demo_ops_t *ops);
/* Remove the device `ops`. Nothing happens if another one is registered. Thread context.
 * 장치 `ops`를 제거한다. 다른 장치가 등록돼 있으면 아무것도 하지 않는다. 스레드 문맥에서 쓴다. */
void demo_dev_unregister(const demo_ops_t *ops);
/* Keep `value`, for whoever looks at the firmware from outside. Any context.
 * 외부에서 펌웨어를 살펴볼 수 있도록 `value`를 보관한다. 모든 문맥에서 쓴다. */
void demo_report(int value);

#endif /* MODHOST_H / MODHOST_H 끝 */
