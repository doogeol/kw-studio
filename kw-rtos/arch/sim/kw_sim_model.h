/* Host simulation: the interface between a behavioural model of an IP block and whoever hosts it: the simulated register
 * bus (kw_sim_bus.c) or the instruction simulator (tests/emu), which loads the same object with ctypes. Hence only plain
 * function pointers and fixed-width integers.
 *
 * A model is tests/models/<ip>_model.c. It keeps its state in one object, calls its host through struct kw_sim_env only,
 * never the bus or the kernel by name, and reports every misuse by the driver with violation(). The host makes one call
 * into its models at a time: a model needs no lock.
 * 호스트 시뮬레이션에서 IP 블록의 동작 모델과 이를 실행하는 쪽 사이의 인터페이스다. 모의 레지스터 버스(kw_sim_bus.c)와
 * ctypes로 같은 객체를 로드하는 명령어 시뮬레이터(tests/emu)가 함께 쓰므로 일반 함수 포인터와 고정 폭 정수만 쓴다. 모델은
 * tests/models/<ip>_model.c에 있다. 상태를 객체 하나에 보관하고 struct kw_sim_env를 통해서만 호스트를 호출한다. 버스나 커널을
 * 이름으로 직접 호출하지 않으며 드라이버의 모든 오용을 violation()으로 보고한다. 호스트는 모델 호출을 한 번에 하나씩만 하므로
 * 모델에 잠금이 필요 없다. */
#ifndef KW_SIM_MODEL_H
#define KW_SIM_MODEL_H

#include <stdint.h>

/* What a model may ask of its host, from inside its callbacks and its init function. The first argument is always
 * env->host.
 * 모델이 콜백과 초기화 함수 안에서 호스트에 요청할 수 있는 기능이다. 첫 인자는 항상 env->host다. */
struct kw_sim_env {
    void *host;
    uint64_t (*now_us)(void *host);                                 /* virtual time, microseconds / 마이크로초 단위 가상 시간 */
    void (*irq_set)(void *host, uint32_t line, int level);          /* drives an interrupt line: 1 high, 0 low
         * 인터럽트 라인을 구동한다. 1은 높음, 0은 낮음이다. */
    /* Memory as the device sees it. 0, or -1 when it may not touch that memory (counted as a violation).
     * 장치가 보는 메모리다. 성공하면 0, 접근할 수 없는 메모리면 -1이며 위반으로 센다. */
    int  (*mem_read)(void *host, uint32_t bus_addr, void *buf, uint32_t len);
    int  (*mem_write)(void *host, uint32_t bus_addr, const void *buf, uint32_t len);
    /* The driver broke a rule of the IP (wrote a read-only bit, started while busy ...).
     * 드라이버가 읽기 전용 비트에 쓰거나 동작 중 다시 시작하는 등 IP 규칙을 어겼다. */
    void (*violation)(void *host, const char *what, uint32_t a, uint32_t b);
    /* DMA controllers: one access to memory or to a register of another model (only from tick()), and the request lines.
     * Rules and results: kw_sim_bus_master_read() ... kw_sim_req_get() in kw_sim_bus.h.
     * DMA 컨트롤러는 tick()에서만 메모리나 다른 모델의 레지스터에 한 번 접근할 수 있다. 요청 라인도 제공한다. 규칙과 결과는
     * kw_sim_bus.h의 kw_sim_bus_master_read()부터 kw_sim_req_get()까지를 참고한다. */
    int  (*master_read)(void *host, uint32_t addr, uint32_t width, uint32_t *value);
    int  (*master_write)(void *host, uint32_t addr, uint32_t width, uint32_t value);
    void (*req_set)(void *host, uint32_t req, int level);
    int  (*req_get)(void *host, uint32_t req);
};

/* What the host calls. off: byte offset in the register block; width: 1, 2 or 4 bytes, off a multiple of it. A model
 * without registers, which only other models reach (link below), has neither read nor write.
 * 호스트가 호출하는 함수다. off는 레지스터 블록 내 바이트 오프셋이고 width는 1, 2, 4바이트다. off는 width의 배수다. 다른
 * 모델만 접근하는 레지스터 없는 모델(아래 link)은 read와 write가 모두 없다. */
struct kw_sim_model_ops {
    uint32_t (*read)(void *model, uint32_t off, uint32_t width);    /* value in the low bits / 값은 하위 비트에 있다. */
    void     (*write)(void *model, uint32_t off, uint32_t width, uint32_t value);
    void     (*tick)(void *model);                                  /* optional: virtual time has advanced
         * 선택 사항이다. 가상 시간이 진행됐다. */
};

/* How one instance is wired up. Unused members are 0.
 * 인스턴스 하나의 연결 구성이다. 쓰지 않는 멤버는 0이다. */
struct kw_sim_model_cfg {
    uint32_t irq[4];                /* interrupt lines / 인터럽트 라인 */
    uint32_t param[8];              /* model specific / 모델별 값 */
    void    *link[2];               /* objects of other models, e.g. the card behind a host controller; they exist already
                                     * 호스트 컨트롤러 뒤의 카드처럼 이미 존재하는 다른 모델의 객체다. */
};

/* One per model, exported as <name>_model_desc.
 * 모델당 하나이며 <name>_model_desc로 내보낸다. */
struct kw_sim_model_desc {
    const char *name;
    uint32_t size;                  /* bytes of one model object / 모델 객체 하나의 바이트 수 */
    const struct kw_sim_model_ops *ops;     /* NULL: neither registers nor a tick / NULL이면 레지스터와 tick이 모두 없다. */
    /* Power-on state of `size` bytes at model, whatever they held. env must stay valid, cfg only during the call.
     * model의 `size`바이트를 기존 값과 관계없이 전원을 켠 직후 상태로 만든다. env는 계속 유효해야 하고 cfg는 호출 중에만
     * 유효하면 된다. */
    void (*init)(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);
};

#endif /* KW_SIM_MODEL_H / KW_SIM_MODEL_H 헤더 가드 끝. */
