/* The unchanged loader for test_fuzz.py. Input: module files, each behind two 32-bit numbers, the size of the pieces in
 * which it is loaded and its own size. The first line of the output is the number of bytes in front of the image, of a
 * driver and of a program. Then a line for each file:
 *   <result> <missing key> <address of the image, 32 bits> [<image and bss, hex>] live <blocks in use>
 * Exit status: 0; 5 after a driver that cannot be unloaded, the rest of the input is not read; others: an error. */
#include "loader_stubs.h"
#include <kw/kw_export.h>

const kw_export_t kw_export_table[] = {
    { 0x11u, (void *)0x101 }, { 0x2223u, (void *)0x20000005 }, { 0x80000001u, (void *)0xFFFFFFF0 }
};
const uint32_t kw_export_count = 3;

/* Reads what is synchronised: an address or a length outside the block is an error for the sanitizer. */
void kw_arch_code_sync(const void *addr, uint32_t len)
{
    volatile uint8_t sum = 0;
    uint32_t i;

    for (i = 0; i < len; i++)
        sum = (uint8_t)(sum ^ ((const uint8_t *)addr)[i]);
}

void kw_heap_free(kw_heap_t *h, void *p) { (void)h; stub_heap_free(p); }
int kw_thread_sleep(uint32_t ticks) { (void)ticks; return KW_OK; }
uint32_t kw_thread_scan_range(uintptr_t lo, uintptr_t hi, uint32_t flags) { (void)lo; (void)hi; (void)flags; return 0; }
uint32_t kw_timer_purge_range(uintptr_t lo, uintptr_t hi) { (void)lo; (void)hi; return 0; }

/* The loader asks for exit() first, if the module has one, then for init(); of a program for main(), which never runs. */
static uint32_t asked;
static int init_ok(void) { return 0; }
static void exit_ok(void) { }
uintptr_t kw_mod_host_fn(uint32_t index);
uintptr_t kw_mod_host_fn(uint32_t index)
{
    (void)index;
    return ++asked == 1u ? (uintptr_t)exit_ok : (uintptr_t)init_ok;
}

#define HEAD ((uint32_t)48)             /* registry entry of a 64-bit host: test_module.c checks it */
static uint8_t in[1u << 20];

int main(void)
{
    static char *args[] = { "a", "bc" };
    uint32_t frame[2];

    printf("%u %u\n", HEAD, HEAD + (unsigned)sizeof(kw_thread_t));
    (void)kw_mod_init(NULL, STUB_HEAP_MAX);
    while (fread(frame, 4, 2, stdin) == 2) {
        uint32_t chunk = frame[0], size = frame[1], pos, i;
        int driver, permanent, r;
        kw_mod_loader_t ld;

        if (chunk == 0 || size > sizeof(in) || fread(in, 1, size, stdin) != size)
            return 2;
        kw_mod_load_begin(&ld);
        for (pos = 0; pos < size; pos += chunk) {       /* each piece in a block of its own size */
            uint32_t n = size - pos < chunk ? size - pos : chunk;
            uint8_t *piece = (uint8_t *)malloc(n);

            if (!piece)
                return 2;
            memcpy(piece, in + pos, n);
            (void)kw_mod_load_write(&ld, piece, n);
            free(piece);
        }
        driver = size > 18u && in[18] == KW_MOD_DRIVER;
        permanent = driver && in[14] == 0xFFu && in[15] == 0xFFu;
        asked = permanent ? 1u : 0u;
        r = kw_mod_load_end(&ld, KW_MOD_COMMIT, 2, args);
        {   /* where the image was, also of a file that was refused; only used if a block was allocated */
            uintptr_t a = (uintptr_t)1 << (size > 22u ? in[22] & 7u : 3u);
            uintptr_t head = HEAD + (size > 18u && in[18] == KW_MOD_APP ? sizeof(kw_thread_t) : 0u);

            printf("%d %u %u", r, (unsigned)ld.miss, (unsigned)(((uintptr_t)stub_last + head + a - 1u) & ~(a - 1u)));
        }
        if (r == KW_OK) {
            char name[KW_MOD_NAME_LEN];
            kw_mod_status_t st;

            if (kw_mod_list(&st, 1) != 1)
                return 3;
            putchar(' ');
            for (i = 0; i < 4u * ((uint32_t)ld.hdr.image_words + ld.hdr.bss_words); i++)
                printf("%02x", ((const uint8_t *)st.base)[i]);
            memcpy(name, st.name, sizeof(name));
            if ((kw_mod_unload(name) == KW_OK) == permanent)
                return 4;
            if (permanent) {
                printf(" keep\n");
                return 5;
            }
        }
        printf(" live %ld\n", stub_live);
    }
    return 0;
}
