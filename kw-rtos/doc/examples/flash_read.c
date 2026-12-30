/* ref_m3. A NOR offset is measured in bytes. Supply a writable 16-byte buffer.
 * ref_m3의 NOR 오프셋 단위는 바이트다. 결과를 받을 16바이트 버퍼를 준비한다. */
#include <kw/typed.h>

static int read16(const kw_flash_t flash, uint8_t buf[16])
{
    const struct kw_device *const dev = kw_flash_unwrap(flash);
    int rc;

    if (dev == NULL)
        return KW_ENODEV;
    rc = kw_dev_get(dev);
    if (rc != KW_OK)
        return rc;
    rc = kw_flash_read(flash, 0x1000u, buf, 16u);
    kw_dev_put(dev);
    return rc;
}

/* Built-in apps and modules. Names of other classes return KW_ENODEV.
 * 펌웨어에 포함된 앱과 동적 모듈 모두 쓸 수 있다. 다른 종류의 장치 이름에는 KW_ENODEV를 반환한다. */
int read_named(const char *name, uint8_t buf[16])
{
    return read16(kw_flash_find(name), buf);
}

#ifndef KW_MODULE_BUILD
/* Built-in app. Substituting KW_HANDLE(UART0) fails to compile.
 * 펌웨어에 포함된 앱에서 사용한다. KW_HANDLE(UART0)로 바꾸면 컴파일할 수 없다. */
int read_fixed(uint8_t buf[16])
{
    return read16(KW_HANDLE(NOR0), buf);
}

/* Select before starting the readers. A failed reconfiguration must clear the old selection.
 * 읽기 스레드를 시작하기 전에 선택한다. 다시 선택할 때 실패하면 이전 핸들도 지운다. */
struct settings_reader {
    kw_flash_t flash;
};

static inline int settings_select(struct settings_reader *reader, const char *name)
{
    if (reader == NULL)
        return KW_EINVAL;
    reader->flash = kw_flash_bind(KW_HANDLE(NOR0), kw_dev_find(name));
    return reader->flash.slot != 0u ? KW_OK : KW_ENODEV;
}

/* If a runtime selection must name NOR0, even another valid flash must be refused.
 * 이름으로 받은 장치가 반드시 NOR0여야 한다면 다른 플래시도 거부한다. */
int read_only_nor0(const char *name, uint8_t buf[16])
{
    struct settings_reader reader;
    int rc = settings_select(&reader, name);

    return rc == KW_OK ? read16(reader.flash, buf) : rc;
}
#endif
