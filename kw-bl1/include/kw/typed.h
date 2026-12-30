/**
 * @file
 * \~english @brief One-byte class handles. Slot zero is invalid. Slots never cross a boot stage.
 * \~korean  @brief 클래스마다 다른 1바이트 핸들이다. 0은 무효이며 다음 부팅 단계로 전달하지 않는다.
 */
#ifndef KW_TYPED_H
#define KW_TYPED_H
#include <kw/class.h>
#include <kw/drivers/clock.h>
#include <kw/drivers/flash.h>
#include <kw/drivers/mmc.h>
#include <kw/drivers/serial.h>
#include <kw/drivers/spi.h>
#include <kw/drivers/watchdog.h>
#include <kw/emmc.h>

#define KW_DECLARE_HANDLE(name, id)                                                      \
    typedef struct kw_##name##_handle { uint8_t slot; } kw_##name##_t;                   \
    KW_INLINE const struct kw_device *kw_##name##_unwrap(kw_##name##_t h)                \
    {                                                                                    \
        return kw_dev_resolve_slot(h.slot, KW_CLASS_##id);                                \
    }                                                                                    \
    KW_INLINE kw_##name##_t kw_##name##_bind(kw_##name##_t expected,                      \
                                              const struct kw_device *candidate)          \
    {                                                                                    \
        return candidate && candidate == kw_##name##_unwrap(expected)                    \
            ? expected : (kw_##name##_t){ 0u };                                          \
    }
KW_DT_CLASSES(KW_DECLARE_HANDLE)
#undef KW_DECLARE_HANDLE
#define KW_MAKE_HANDLE(name, n) ((kw_##name##_t){ (n) })
#define KW_HANDLE(alias) KW_DT_HANDLE_##alias

/* _Generic selects a function, so an argument with side effects runs once. A different handle
 * is not convertible to a device pointer. Raw pointers still go through the class check.
 * 인자는 한 번만 평가한다. 다른 종류의 핸들은 컴파일 단계에서, 포인터는 클래스 함수에서 거절한다. */
KW_INLINE const struct kw_device *kw_handle_raw(const struct kw_device *dev) { return dev; }
#define KW_HANDLE_ARG(name, d) _Generic((d), kw_##name##_t: kw_##name##_unwrap, default: kw_handle_raw)(d)

#define kw_flash_init(d) kw_flash_init(KW_HANDLE_ARG(flash, d))
#define kw_flash_read(d, ...) kw_flash_read(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_flash_program(d, ...) kw_flash_program(KW_HANDLE_ARG(flash, d), __VA_ARGS__)
#define kw_mmc_init(d) kw_mmc_init(KW_HANDLE_ARG(mmc, d))
#define kw_mmc_read(d, ...) kw_mmc_read(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_mmc_write(d, ...) kw_mmc_write(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_mmc_done(d) kw_mmc_done(KW_HANDLE_ARG(mmc, d))
#define kw_mmc_host_init(d) kw_mmc_host_init(KW_HANDLE_ARG(mmc, d))
#define kw_mmc_host_clock(d, ...) kw_mmc_host_clock(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_mmc_host_read512(d, ...) kw_mmc_host_read512(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_mmc_host_write512(d, ...) kw_mmc_host_write512(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_mmc_host_cmd(d, ...) kw_mmc_host_cmd(KW_HANDLE_ARG(mmc, d), __VA_ARGS__)
#define kw_spi_init(d) kw_spi_init(KW_HANDLE_ARG(spi, d))
#define kw_spi_cs(d, ...) kw_spi_cs(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_spi_xfer(d, ...) kw_spi_xfer(KW_HANDLE_ARG(spi, d), __VA_ARGS__)
#define kw_uart_init(d) kw_uart_init(KW_HANDLE_ARG(serial, d))
#define kw_uart_putc(d, ...) kw_uart_putc(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_uart_getc(d, ...) kw_uart_getc(KW_HANDLE_ARG(serial, d), __VA_ARGS__)
#define kw_uart_flush(d) kw_uart_flush(KW_HANDLE_ARG(serial, d))
#endif
