/* Model of a common kind of chip on an I2C bus: 256 registers of 8 bits. The first byte written after the address is the
 * register pointer, further bytes go into the registers from there on; a read delivers the registers from the pointer on.
 * The pointer stays between transfers. It has no registers on the system bus: it hangs on an I2C controller model.
 * 8비트 레지스터 256개를 가진 일반적인 I2C 칩의 모델이다. 주소 뒤의 첫 쓰기 바이트가 레지스터 포인터다. 이후 바이트는 그
 * 위치부터 레지스터에 쓰며 읽을 때도 포인터가 가리키는 레지스터부터 반환한다. 전송 사이에도 포인터가 유지된다. 시스템 버스에는
 * 레지스터가 없으며 I2C 컨트롤러 모델에 연결된다. */
#ifndef I2C_REGDEV_MODEL_H
#define I2C_REGDEV_MODEL_H

#include "xi2c_model.h"

struct i2c_regdev_model {
    struct i2c_target bus;              /* first: what the bus calls; bus.stretch_us: SCL is held that long in every byte
                                         * 첫 멤버는 버스가 호출하는 인터페이스다. 바이트마다 bus.stretch_us만큼 SCL을 잡아
                                         * 둔다. */
    uint8_t addr;
    uint8_t ptr;
    uint8_t count;                      /* bytes written since START / START 이후 쓴 바이트 수 */
    uint8_t absent;                     /* 1: does not acknowledge its address / 1이면 자신의 주소에 ACK를 보내지 않는다. */
    uint32_t nack_at;                   /* data byte + 1 that it refuses, counted from the START; 0: none
                                         * START부터 세어 거부할 데이터 바이트 번호에 1을 더한 값이다. 0이면 거부하지 않는다. */
    uint32_t stops;                     /* STOPs of exchanges with this chip / 이 칩과의 통신에서 발생한 STOP 횟수 */
    uint8_t addressed;
    uint8_t reg[256];
};
extern const struct kw_sim_model_desc i2c_regdev_model_desc;    /* neither registers nor a tick / 레지스터도 틱도 없다. */
/* cfg->param[0]: 7-bit address; cfg->param[1]: stretch_us. All registers are 0. env is not used.
 * cfg->param[0]은 7비트 주소이고 cfg->param[1]은 stretch_us다. 모든 레지스터는 0이며 env는 쓰지 않는다. */
void i2c_regdev_model_init(void *model, const struct kw_sim_env *env, const struct kw_sim_model_cfg *cfg);

#endif /* I2C_REGDEV_MODEL_H / I2C_REGDEV_MODEL_H 헤더 가드 */
