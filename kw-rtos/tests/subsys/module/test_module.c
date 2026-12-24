/* kw-rtos host tests: module loader: validation of files. */
#include "kw_test_pool.h"
#include "kw/kw_module.h"

/* ---- 28. module loader: validation (host cannot execute ARM modules) --- */
static uint32_t crc32_ref(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        int k;
        c ^= *p++;
        for (k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
    }
    return ~c;
}

static void test_module_validation(void)
{
    static uint8_t arena[4096] __attribute__((aligned(8)));
    static uint8_t file[32 + 64 + 4];
    kw_mod_header_t h = { KW_MOD_MAGIC, 0x1234, 64, 16, 1, 0, sizeof(file), 0 };
    kw_mod_status_t st[2];
    kw_mod_loader_t ld;
    uint32_t free0, i;

    CHECK(kw_mod_init(arena, sizeof(arena), 0x1234) == KW_OK);
    free0 = kw_mod_free_bytes();
    memset(file, 0, sizeof(file));
    memcpy(file + 32, "fake", 5);
    memcpy(file, &h, 32);
    h.crc32 = crc32_ref(file, sizeof(file));
    memcpy(file, &h, 32);

    /* Well-formed container, but there is no ARM code to run here. */
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);
    CHECK(kw_mod_load(file, sizeof(file) - 1, NULL) == KW_ENOEXEC);  /* truncated */
    CHECK(kw_mod_load(file, 10, NULL) == KW_ENOEXEC);
    file[40] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);      /* bad CRC */
    file[40] ^= 1;
    file[4] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_EVERSION);     /* other kernel */
    file[4] ^= 1;
    file[0] ^= 1;
    CHECK(kw_mod_load(file, sizeof(file), NULL) == KW_ENOEXEC);      /* bad magic */
    file[0] ^= 1;
    kw_mod_load_begin(&ld);
    for (i = 0; i < sizeof(file); i++)
        (void)kw_mod_load_write(&ld, &file[i], 1);
    CHECK(ld.got == sizeof(file) && ld.error == KW_OK);              /* streamed fully */
    CHECK(kw_mod_load_end(&ld, 0, NULL) == KW_EINVAL);               /* abandoned */
    CHECK(kw_mod_free_bytes() == free0);                             /* nothing leaked */
    CHECK(kw_mod_list(st, 2) == 0);
    CHECK(kw_mod_unload("nope") == KW_EINVAL);
}

KW_TESTS_BEGIN
    KW_TEST(test_module_validation)
KW_TESTS_END
