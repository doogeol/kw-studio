/**
 * @file
 * \~english @brief Optional C11 device handles for applications. Use KW_HANDLE(NOR0) or kw_flash_find("nor0").
 *           Acquiring a handle does not acquire a reference. Use kw_dev_get() and kw_dev_put() as usual.
 * \~korean  @brief 앱용 C11 장치 타입이다. KW_HANDLE(NOR0) 또는 kw_flash_find("nor0")로 얻는다.
 *           핸들을 얻어도 참조 수는 바뀌지 않는다. 기존처럼 kw_dev_get()과 kw_dev_put()을 사용한다.
 */
#ifndef KW_TYPED_H
#define KW_TYPED_H

#include <kw/device.h>

#if KW_CFG_DRIVER_MODEL
#include <kw/class.h>
#include <kw/drivers/block.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/timer.h>
#include <kw/drivers/watchdog.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/i2c.h>
#include <kw/drivers/i2c_map.h>
#include <kw/drivers/spmi.h>
#include <kw/drivers/dma.h>
#include <kw/emmc.h>
#include <kw/fmt.h>
#include <kw/supervise.h>
#include <kw/serial_shell.h>

#if defined(KW_DT_RESOLVE) && !defined(KW_MODULE_BUILD)
#define KW_HANDLE_RESOLVE(id, s) KW_DT_RESOLVE(id, s)
#else
#define KW_HANDLE_RESOLVE(id, s) kw_dev_resolve_slot(s, KW_CLASS_##id)
#endif

/* One byte per handle. The C types are distinct even when warnings are disabled.
 * 핸들 하나는 1바이트다. 경고 옵션에 관계없이 C에서 서로 다른 타입이다. */
#define KW_DECLARE_HANDLE(kind, name, id)                                                 \
    typedef struct kw_##kind##_handle { uint8_t slot; } kw_##name##_t;                    \
    static inline kw_##name##_t kw_##name##_find(const char *alias)                       \
    {                                                                                     \
        return (kw_##name##_t){ kw_dev_find_slot(alias, KW_CLASS_##id) };                 \
    }                                                                                     \
    static inline const struct kw_device *kw_##name##_unwrap(kw_##name##_t handle)        \
    {                                                                                     \
        return KW_HANDLE_RESOLVE(id, handle.slot);                                        \
    }                                                                                     \
    static inline kw_##name##_t kw_##name##_bind(kw_##name##_t expected,                  \
                                                 const struct kw_device *candidate)       \
    {                                                                                     \
        return candidate != NULL && candidate == kw_##name##_unwrap(expected)             \
            ? expected : (kw_##name##_t){ 0u };                                           \
    }

KW_DECLARE_HANDLE(clock, clock, CLOCK)
KW_DECLARE_HANDLE(timer, hwtimer, TIMER)
KW_DECLARE_HANDLE(serial, serial, SERIAL)
KW_DECLARE_HANDLE(i2c, i2c, I2C)
KW_DECLARE_HANDLE(spi, spi, SPI)
KW_DECLARE_HANDLE(spmi, spmi, SPMI)
KW_DECLARE_HANDLE(dma, dma, DMA)
KW_DECLARE_HANDLE(mmc, mmc, MMC)
KW_DECLARE_HANDLE(flash, flash, FLASH)
KW_DECLARE_HANDLE(block, block, BLOCK)
KW_DECLARE_HANDLE(watchdog, watchdog, WATCHDOG)
KW_DECLARE_HANDLE(hwlock, hwlock, HWLOCK)
#undef KW_DECLARE_HANDLE
#undef KW_HANDLE_RESOLVE

#ifndef KW_MODULE_BUILD
#define KW_MAKE_HANDLE(kind, d) ((struct kw_##kind##_handle){ (d) })
#define KW_HANDLE(alias) KW_DT_HANDLE_##alias
#endif

static inline const struct kw_device *kw_handle_raw(const struct kw_device *dev) { return dev; }

/* The controlling expression is not evaluated. The selected function evaluates the argument once.
 * 선택식은 실행하지 않고 선택된 함수에서만 인자를 한 번 평가한다. */
#define KW_HANDLE_ARG(name, d) _Generic((d), kw_##name##_t: kw_##name##_unwrap, default: kw_handle_raw)(d)
#define KW_HANDLE_DEVICE(d) _Generic((d), \
    kw_clock_t: kw_clock_unwrap, \
    kw_hwtimer_t: kw_hwtimer_unwrap, \
    kw_serial_t: kw_serial_unwrap, \
    kw_i2c_t: kw_i2c_unwrap, \
    kw_spi_t: kw_spi_unwrap, \
    kw_spmi_t: kw_spmi_unwrap, \
    kw_dma_t: kw_dma_unwrap, \
    kw_mmc_t: kw_mmc_unwrap, \
    kw_flash_t: kw_flash_unwrap, \
    kw_block_t: kw_block_unwrap, \
    kw_watchdog_t: kw_watchdog_unwrap, \
    kw_hwlock_t: kw_hwlock_unwrap, \
    default: kw_handle_raw)(d)

#define kw_dev_get(d) kw_dev_get(KW_HANDLE_DEVICE(d))
#define kw_dev_put(d) kw_dev_put(KW_HANDLE_DEVICE(d))
#define kw_dev_state(d) kw_dev_state(KW_HANDLE_DEVICE(d))
#define kw_dev_is_ready(d) kw_dev_is_ready(KW_HANDLE_DEVICE(d))
#define kw_dev_error(d) kw_dev_error(KW_HANDLE_DEVICE(d))

#define kw_flash_read(d, ...) kw_flash_read(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_geometry(d, ...) kw_flash_geometry(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_info(d, ...) kw_flash_info(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_write(d, ...) kw_flash_write(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_erase(d, ...) kw_flash_erase(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_protect(d, ...) kw_flash_protect(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_protection(d, ...) kw_flash_protection(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_sreg(d, ...) kw_flash_sreg(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_seal(d, ...) kw_flash_seal(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_sec_read(d, ...) kw_flash_sec_read(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_sec_unlock(d, ...) kw_flash_sec_unlock(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_sec_write(d, ...) kw_flash_sec_write(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_sec_erase(d, ...) kw_flash_sec_erase(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_uid(d, ...) kw_flash_uid(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_cmd(d, ...) kw_flash_cmd(KW_HANDLE_ARG(flash, d), __VA_ARGS__)

#define kw_block_read(d, ...) kw_block_read(KW_HANDLE_ARG(block, d), __VA_ARGS__)
#define kw_block_write(d, ...) kw_block_write(KW_HANDLE_ARG(block, d), __VA_ARGS__)
#define kw_block_geometry(d, ...) kw_block_geometry(KW_HANDLE_ARG(block, d), __VA_ARGS__)
#define kw_block_sync(d) kw_block_sync(KW_HANDLE_ARG(block, d))

#define kw_clkdev_enable(d, ...) kw_clkdev_enable(KW_HANDLE_ARG(clock, d), __VA_ARGS__)
#define kw_clkdev_disable(d, ...) kw_clkdev_disable(KW_HANDLE_ARG(clock, d), __VA_ARGS__)
#define kw_clkdev_get_rate(d, ...) kw_clkdev_get_rate(KW_HANDLE_ARG(clock, d), __VA_ARGS__)
#define kw_clkdev_set_rate(d, ...) kw_clkdev_set_rate(KW_HANDLE_ARG(clock, d), __VA_ARGS__)

#define kw_hwtimer_read(d) kw_hwtimer_read(KW_HANDLE_ARG(hwtimer, d))
#define kw_hwtimer_get_freq(d) kw_hwtimer_get_freq(KW_HANDLE_ARG(hwtimer, d))
#define kw_hwtimer_set_alarm(d, ...) kw_hwtimer_set_alarm(KW_HANDLE_ARG(hwtimer, d), __VA_ARGS__)
#define kw_hwtimer_cancel_alarm(d) kw_hwtimer_cancel_alarm(KW_HANDLE_ARG(hwtimer, d))
#define kw_hwtimer_set_periodic(d, ...) kw_hwtimer_set_periodic(KW_HANDLE_ARG(hwtimer, d), __VA_ARGS__)
#define kw_hwtimer_us_to_counts(d, ...) kw_hwtimer_us_to_counts(KW_HANDLE_ARG(hwtimer, d), __VA_ARGS__)

#define kw_wdt_start(d) kw_wdt_start(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_feed(d) kw_wdt_feed(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_set_timeout(d, ...) kw_wdt_set_timeout(KW_HANDLE_ARG(watchdog, d), __VA_ARGS__)
#define kw_wdt_stop(d) kw_wdt_stop(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_get_timeout(d) kw_wdt_get_timeout(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_time_left(d) kw_wdt_time_left(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_status(d) kw_wdt_status(KW_HANDLE_ARG(watchdog, d))
#define kw_wdt_service_start(d, ...) kw_wdt_service_start(KW_HANDLE_ARG(watchdog, d), __VA_ARGS__)

#define kw_spi_lock(d) kw_spi_lock(KW_HANDLE_ARG(spi, d))
#define kw_spi_unlock(d) kw_spi_unlock(KW_HANDLE_ARG(spi, d))
#define kw_spi_transfer(d, ...) kw_spi_transfer(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_spi_transfer_held(d, ...) kw_spi_transfer_held(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_spi_mem(d, ...) kw_spi_mem(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_spi_mem_held(d, ...) kw_spi_mem_held(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_spi_write_then_read(d, ...) kw_spi_write_then_read(KW_HANDLE_ARG(spi, d), __VA_ARGS__)

#define kw_serial_printf(d, ...) kw_serial_printf(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_vprintf(d, ...) kw_serial_vprintf(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
/* A raw NULL explicitly requests software-only supervision. A failed lookup must never select it.
 * 명시적인 NULL만 워치독 없는 감시를 요청한다. 핸들 조회에 실패하면 감시를 시작하지 않는다. */
static inline int kw_sup_start_handle(kw_watchdog_t wdt, uint32_t period_ms)
{
    const struct kw_device *dev = kw_watchdog_unwrap(wdt);

    return dev != NULL ? kw_sup_start(dev, period_ms) : KW_EINVAL;
}
#define kw_sup_start(d, ms) _Generic((d), kw_watchdog_t: kw_sup_start_handle, default: kw_sup_start)((d), (ms))

#if KW_CFG_SHELL
#define kw_shell_serial_io(io, d) kw_shell_serial_io((io), KW_HANDLE_ARG(serial, d))
#endif
#define kw_serial_read(d, ...) kw_serial_read(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_write(d, ...) kw_serial_write(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_write_text(d, ...) kw_serial_write_text(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_write_atomic(d, ...) kw_serial_write_atomic(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_write_polled(d, ...) kw_serial_write_polled(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_flush(d, ...) kw_serial_flush(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_configure(d, ...) kw_serial_configure(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_get_config(d, ...) kw_serial_get_config(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_get_stats(d, ...) kw_serial_get_stats(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_set_rx_callback(d, ...) kw_serial_set_rx_callback(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_serial_rx_avail(d) kw_serial_rx_avail(KW_HANDLE_ARG(serial, d))

#define kw_i2c_lock(d) kw_i2c_lock(KW_HANDLE_ARG(i2c, d))
#define kw_i2c_unlock(d) kw_i2c_unlock(KW_HANDLE_ARG(i2c, d))
#define kw_i2c_transfer(d, ...) kw_i2c_transfer(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_write_read(d, ...) kw_i2c_write_read(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_write(d, ...) kw_i2c_write(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_read(d, ...) kw_i2c_read(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_set_speed(d, ...) kw_i2c_set_speed(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_set_timeout(d, ...) kw_i2c_set_timeout(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_recover(d) kw_i2c_recover(KW_HANDLE_ARG(i2c, d))
#if KW_CFG_I2C_MAP
#define kw_i2c_port_bind(p, d, ...) kw_i2c_port_bind((p), KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#endif
#define kw_i2c_target_reply(d, ...) kw_i2c_target_reply(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_target_cut(d, ...) kw_i2c_target_cut(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_target_get_stats(d, ...) kw_i2c_target_get_stats(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_target_register(d, ...) kw_i2c_target_register(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)
#define kw_i2c_target_unregister(d, ...) kw_i2c_target_unregister(KW_HANDLE_ARG(i2c, d), __VA_ARGS__)

#define kw_spmi_read(d, ...) kw_spmi_read(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_write(d, ...) kw_spmi_write(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_update(d, ...) kw_spmi_update(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_command(d, ...) kw_spmi_command(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_reg_read(d, ...) kw_spmi_reg_read(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_reg_write(d, ...) kw_spmi_reg_write(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_reg0_write(d, ...) kw_spmi_reg0_write(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_ext_read(d, ...) kw_spmi_ext_read(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_ext_write(d, ...) kw_spmi_ext_write(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_extl_read(d, ...) kw_spmi_extl_read(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)
#define kw_spmi_extl_write(d, ...) kw_spmi_extl_write(KW_HANDLE_ARG(spmi, d), __VA_ARGS__)

#define kw_dma_request(d, ...) kw_dma_request(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_release(d, ...) kw_dma_release(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_burst(d, ...) kw_dma_burst(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_start(d, ...) kw_dma_start(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_stop(d, ...) kw_dma_stop(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_status(d, ...) kw_dma_status(KW_HANDLE_ARG(dma, d), __VA_ARGS__)
#define kw_dma_poll(d) kw_dma_poll(KW_HANDLE_ARG(dma, d))
#define kw_dma_wait(d, ...) kw_dma_wait(KW_HANDLE_ARG(dma, d), __VA_ARGS__)

#define kw_emmc_read(d, ...) kw_emmc_read(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_emmc_write(d, ...) kw_emmc_write(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#if KW_CFG_EMMC_RELIABLE
#define kw_emmc_write_reliable(d, ...) kw_emmc_write_reliable(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#endif
#define kw_emmc_sync(d) kw_emmc_sync(KW_HANDLE_ARG(mmc, d))
#if KW_CFG_EMMC_ERASE
#define kw_emmc_erase(d, ...) kw_emmc_erase(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#endif
#define kw_emmc_get_info(d, ...) kw_emmc_get_info(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_emmc_get_ext_csd(d, ...) kw_emmc_get_ext_csd(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_emmc_get_status(d, ...) kw_emmc_get_status(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_emmc_quiesce(d) kw_emmc_quiesce(KW_HANDLE_ARG(mmc, d))
#define kw_emmc_restart(d) kw_emmc_restart(KW_HANDLE_ARG(mmc, d))

#endif /* KW_CFG_DRIVER_MODEL */
#endif /* KW_TYPED_H */
