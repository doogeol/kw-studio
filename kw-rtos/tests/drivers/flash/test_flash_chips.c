/* Host test of driver spi_nor on every chip that the model knows: the four makers with 4, 8 and 16 MiB and the parts that
 * share an ID, on controllers with four lines, with one line and with transfers only. The kernel stand-in, one thread. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <kw/drivers/flash.h>
#include <kw/guard.h>
#include "kw_sim_bus.h"
#include "kw_stub_kernel.h"
#include "nor_world.h"
#if SPI_WORLD_IS_Q(3)
#define spi_hw spi_q                            /* the checks look at spi3, which is an xqspi: what both models have has one name */
#endif

static int checks, failures;
#define CHECK(c) do { checks++; if (!(c)) { if (++failures < 60) \
        printf("FAIL %s:%d %s   [%s: %s]\n", __FILE__, __LINE__, #c, nor_hw.p->name, kw_sim_last_violation()); } } while (0)
#ifndef RANDOM_CALLS
#define RANDOM_CALLS 15000
#endif

static uint32_t rnd(void)
{
    static uint32_t s = 1u;

    s = s * 1103515245u + 12345u;
    return s >> 16;
}
static uint32_t rnd32(void) { return rnd() << 16 ^ rnd(); }

static const struct nor_chip_part *P;           /* the chip of the running test */
static int mx(void) { return P->maker == 'M'; }
static uint8_t a[1024], b[1024];

static void fresh(uint32_t i)
{
    P = &nor_chip_parts[i];
    nor_world_keep(&kw_dev_spi3, i);
}
static void started(uint32_t i)
{
    fresh(i);
    CHECK(nor_start_() == KW_OK);
}
static struct kw_flash_info info(void)
{
    struct kw_flash_info fi;

    memset(&fi, 0xEE, sizeof fi);
    CHECK(kw_flash_info(&nor, &fi) == KW_OK);
    return fi;
}
static struct kw_flash_prot prot(uint32_t off, uint32_t len)
{
    struct kw_flash_prot q;

    memset(&q, 0xEE, sizeof q);
    q.ask.off = off;
    q.ask.len = len;
    CHECK(kw_flash_protection(&nor, &q) == KW_OK);
    return q;
}
static int protect(uint32_t off, uint32_t len, uint32_t how)
{
    struct kw_flash_range r = { off, len };

    return kw_flash_protect(&nor, &r, how);
}
static int open_sec(uint32_t reg) { return kw_flash_sec_unlock(&nor, reg, KW_FLASH_SEC_KEY(reg)); }
/* One call for each register that the bytes are in. The first one that fails ends it. */
static int sec_write(uint32_t off, const uint8_t *src, uint32_t len)
{
    struct kw_flash_info fi;
    uint32_t n;
    int r = kw_flash_info(&nor, &fi);

    for (; len != 0u && r == KW_OK; off += n, src += n, len -= n) {
        n = fi.sec_size - off % fi.sec_size;
        n = n < len ? n : len;
        r = open_sec(off / fi.sec_size);
        if (r == KW_OK)
            r = kw_flash_sec_write(&nor, off, src, n);
    }
    return r;
}
static int sec_erase(uint32_t off, uint32_t len)        /* the register of the first byte is opened */
{
    int r = open_sec(off / info().sec_size);

    return r == KW_OK ? kw_flash_sec_erase(&nor, off, len) : r;
}
static int seal(uint32_t what) { return kw_flash_seal(&nor, what, KW_FLASH_SEAL_KEY(what)); }
static int seal_slots(uint32_t what) { return kw_flash_seal(&nor, what, KW_FLASH_SEAL_KEY_SLOTS(what)); }
static void power_and_start(void)
{
    kw_sim_time_advance(100000);
    nor_chip_power_cycle(&nor_hw);
    CHECK(nor_start_() == KW_OK);
}
/* What every test leaves behind. once: the one-time bits that it has asked for. */
static void end(uint32_t once)
{
    CHECK(nor_hw.one_time_sets == once && nor_hw.violations == 0u && nor_hw.bad_mode_bytes == 0u && kw_sim_violations == 0u && nor_buses_free());
}

/* ---- probe, info, array ------------------------------------------------------------------------------- */
static uint32_t lines(uint32_t width, int wr)
{
    if (width == 1u || (P->cr2 && 8u * width <= 33u))      /* MX25R: 8 MHz on more lines against 33 on one */
        return 1u;
    return wr && width == 2u ? 1u : width;
}

static int has(const struct kw_flash_info *fi, uint32_t cap) { return (fi->caps & cap) != 0u; }

static void test_array(const struct kw_device *bus, uint32_t i, uint32_t width)
{
    struct kw_flash_info fi;
    uint32_t k, size, base, n;
    int one_line = bus == &kw_dev_spi1 || bus == &kw_dev_spi2;

    P = &nor_chip_parts[i];
    nor_world(bus, i);
    nor_conf.rx_width = nor_conf.tx_width = (uint8_t)width;
    CHECK(nor_start_() == KW_OK);
    size = nor_hw.size;
    if (one_line)
        width = 1u;
    fi = info();
    CHECK(fi.size == size && fi.part == P->kw_part && memcmp(fi.id, P->id, 3) == 0);
    CHECK(fi.lines_rd == lines(width, 0) && fi.lines_wr == lines(width, 1));
    CHECK(fi.sec_count == (mx() ? P->otp : P->nsec) && fi.sec_size == (mx() ? 512u : P->secsz) && fi.uid_len == P->uid);
    CHECK(fi.erase_min == (P->page ? 256u : 4096u) && fi.ms_erase_64k * 1000u >= nor_hw.t_64k && fi.ms_erase_4k * 1000u >= nor_hw.t_4k);
    CHECK(!has(&fi, KW_FLASH_CAP_UNKNOWN) && !has(&fi, KW_FLASH_CAP_AMBIGUOUS) && has(&fi, KW_FLASH_CAP_PROT) && has(&fi, KW_FLASH_CAP_QUAD));
    CHECK(has(&fi, KW_FLASH_CAP_PROT_VOLATILE) == P->vol && has(&fi, KW_FLASH_CAP_UNITS) == (P->wps || P->dpb));
    CHECK(has(&fi, KW_FLASH_CAP_FAIL_BITS) == (P->fail2 || mx()) && has(&fi, KW_FLASH_CAP_SEC) && has(&fi, KW_FLASH_CAP_SEC_ERASE) == !mx());
    CHECK(has(&fi, KW_FLASH_CAP_BOTTOM_ONEWAY) == mx() && has(&fi, KW_FLASH_CAP_UNITS_ONEWAY) == P->dpb);
    CHECK(has(&fi, KW_FLASH_CAP_SEAL_POWER) == !mx() && has(&fi, KW_FLASH_CAP_SEAL_PERM) == P->perm);
    CHECK(has(&fi, KW_FLASH_CAP_ERASE_PAGE) == P->page && has(&fi, KW_FLASH_CAP_ERASE_64K) && has(&fi, KW_FLASH_CAP_ERASE_32K));

    for (k = 0; k < sizeof a; k++)
        a[k] = (uint8_t)rnd();
    for (k = 0; k < 3u; k++) {                              /* at 0, across a 64 KiB border, at the end */
        base = k == 0u ? 0u : k == 1u ? 0x20000u - 99u : size - 600u;
        CHECK(kw_flash_write(&nor, base, a, 600u) == KW_OK && kw_flash_read(&nor, base, b + 1, 600u) == KW_OK);
        CHECK(memcmp(a, b + 1, 600u) == 0 && memcmp(a, nor_array + base, 600u) == 0);
    }
    n = nor_hw.count[0x02] + nor_hw.count[0x32] + nor_hw.count[0x38];
    CHECK(n == 3u + 3u + 3u && nor_hw.count[lines(width, 1) == 1u ? 0x02 : mx() ? 0x38 : 0x32] == n);
    CHECK(nor_hw.count[lines(width, 0) == 1u ? 0x0B : lines(width, 0) == 2u ? 0x3B : 0xEB] == 3u);

    memset(nor_hw.count, 0, sizeof nor_hw.count);
    CHECK(kw_flash_erase(&nor, 0u, 0x21000u) == KW_OK);
    CHECK(nor_hw.count[0xD8] == 2u && nor_hw.count[0x20] == 1u && nor_hw.count[0x52] == 0u && nor_hw.count[0x06] == 3u);
    CHECK(nor_array[0] == 0xFFu && nor_array[0x20FFFu] == 0xFFu && nor_array[size - 1u] == a[599]);
    CHECK(kw_flash_erase(&nor, size - 0x9000u, 0x9000u) == KW_OK && nor_hw.count[0x52] + nor_hw.count[0x20] == 3u && nor_array[size - 1u] == 0xFFu);
    if (P->page) {
        CHECK(kw_flash_write(&nor, 0u, a, 768u) == KW_OK && kw_flash_erase(&nor, 256u, 256u) == KW_OK && nor_hw.count[0x81] == 1u);
        CHECK(memcmp(nor_array, a, 256) == 0 && memcmp(nor_array + 512, a + 512, 256) == 0 && nor_array[256] == 0xFF && nor_array[511] == 0xFF);
        CHECK(kw_flash_erase(&nor, 0u, size) == KW_OK && nor_hw.count[0xC7] == 1u && nor_hw.count[0xD8] == 2u && nor_array[0] == 0xFF);
    } else {
        CHECK(kw_flash_erase(&nor, 256u, 256u) == KW_EINVAL);
    }
    /* A write without an erase leaves old AND new. */
    a[0] = 0x3C;
    a[1] = 0x0C;
    CHECK(kw_flash_erase(&nor, 0u, 4096u) == KW_OK && kw_flash_write(&nor, 5u, a, 1u) == KW_OK && kw_flash_write(&nor, 5u, a + 1, 1u) == KW_OK);
    CHECK(kw_flash_read(&nor, 5u, b, 1u) == KW_OK && b[0] == 0x0C);
    end(0);
}

/* ---- quad enable --------------------------------------------------------------------------------------- */
static void test_quad(uint32_t i)
{
    uint32_t n;
    uint8_t qe = mx() ? 0x40 : 0x02, r = mx() ? 0 : 1;

    fresh(i);
    CHECK(nor_start_() == KW_OK && nor_sr_commands() == 1u && (nor_hw.nv[r] & qe) != 0u);       /* once in the life of the chip */
    CHECK(nor_start_() == KW_OK && nor_sr_commands() == 1u);
    power_and_start();
    CHECK(nor_sr_commands() == 1u && nor_hw.count[0x35] * (uint32_t)mx() == 0u);
    end(0);
    fresh(i);                                               /* delivered with the bit set */
    nor_hw.nv[r] = qe;
    nor_chip_power_cycle(&nor_hw);
    CHECK(nor_start_() == KW_OK && nor_sr_commands() == 0u);
    n = lines(4, 0);
    CHECK(info().lines_rd == n);
    end(0);
    fresh(i);                                               /* two lines on the board: the bit stays as it is */
    nor_conf.rx_width = nor_conf.tx_width = 2u;
    CHECK(nor_start_() == KW_OK && nor_sr_commands() == 0u && nor_hw.nv[r] == 0u && info().lines_rd == lines(2, 0) && info().lines_wr == 1u);
    end(0);
    fresh(i);                                               /* four lines to receive, one to send */
    nor_conf.tx_width = 1u;
    CHECK(nor_start_() == KW_OK && info().lines_rd == lines(4, 0) && info().lines_wr == 1u);
    CHECK(kw_flash_read(&nor, 0u, b, 8u) == KW_OK && nor_hw.count[0xEB] == 0u && nor_hw.count[0x6B] == (P->cr2 ? 0u : 1u));
    end(0);
    if (!mx()) {                                            /* the status registers are locked: fewer lines, the same data */
        fresh(i);
        nor_hw.nv[0] = 0x80;
        nor_chip_power_cycle(&nor_hw);
        nor_hw.wp_low = 1;
        nor_array[7] = 0x5A;
        CHECK(nor_start_() == KW_OK && nor_hw.nv[1] == 0u && info().lines_rd == 2u && info().lines_wr == 1u);
        CHECK(kw_flash_read(&nor, 7u, b, 1u) == KW_OK && b[0] == 0x5A && prot(0, 0).sr_lock == KW_FLASH_SR_PIN);
        CHECK(protect(0u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_EPROT);
        end(0);
    }
    if (P->dc) {                                            /* the non-volatile bit for more dummy clocks: 6Bh does not care */
        fresh(i);
        nor_hw.nv[P->dc - 1u] = P->dc == 2u ? 0x10 : 0x01;
        nor_chip_power_cycle(&nor_hw);
        nor_array[7] = 0xA5;
        CHECK(nor_start_() == KW_OK && info().lines_rd == 4u && kw_flash_read(&nor, 7u, b, 1u) == KW_OK && b[0] == 0xA5);
        CHECK(nor_hw.count[0xEB] == 0u && nor_hw.count[0x6B] == 1u && (nor_hw.nv[P->dc - 1u] & (P->dc == 2u ? 0x10 : 0x01)) != 0u);
        end(0);
    }
    if (P->cr31) {                                          /* 81h would erase 512 bytes */
        fresh(i);
        nor_hw.nv[2] = 0x80;
        nor_chip_power_cycle(&nor_hw);
        CHECK(nor_start_() == KW_OK && info().erase_min == 4096u && nor_hw.nv[2] == 0x80u && kw_flash_erase(&nor, 256u, 256u) == KW_EINVAL);
        end(0);
    }
    if (P->shared) {                                        /* nobody names the part: what all of them have, no permanent lock */
        fresh(i);
        nor_conf.part = 0u;
        CHECK(nor_start_() == KW_OK && (info().caps & (KW_FLASH_CAP_AMBIGUOUS | KW_FLASH_CAP_SEAL_PERM)) == KW_FLASH_CAP_AMBIGUOUS);
        CHECK(info().part == (P->maker == 'G' ? KW_NOR_GD25Q64E : mx() ? KW_NOR_MX25L12835F : KW_NOR_P25Q32H));
        CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_EPERM);
        if (P->kw_part != KW_NOR_P25Q32H_D)                 /* that one must be named: its registers are others */
            end(0);
        CHECK(nor_hw.one_time_sets == 0u);
    }
}

/* ---- protection ---------------------------------------------------------------------------------------- */
static void test_protect(uint32_t i)
{
    uint32_t k, how, w[2], n;
    struct kw_flash_range r;
    struct kw_flash_prot q;

    started(i);
    memset(a, 0, 8);
    for (k = 0; k < 128u; k++) {                            /* every setting of the bits: stored and volatile */
        if (mx() ? (k & 0x60u) != 0u : (k & 8u) != 0u)
            continue;
        spi_nor_bp_range(nor_hw.size, (uint32_t)mx(), k, w);
        for (how = KW_FLASH_PROT_VOLATILE; how <= KW_FLASH_PROT_STORED; how++) {
            if (how == KW_FLASH_PROT_VOLATILE && !P->vol) {
                CHECK(protect(w[0], w[1] - w[0], how) == KW_ENOTSUP);
                continue;
            }
            if (mx() && w[0] == 0u && w[1] != 0u && w[1] != nor_hw.size) {
                r = (struct kw_flash_range){ 0u, w[1] };
                CHECK(kw_flash_protect(&nor, &r, how) == KW_EPERM && r.off == 0u && r.len == w[1]);
                continue;
            }
            CHECK(protect(w[0], w[1] - w[0], how) == KW_OK);
            q = prot(0x5000u, 1u);
            CHECK(q.range.off == w[0] && q.range.len == w[1] - w[0] && q.scheme == KW_FLASH_SCHEME_RANGE && q.sr_lock == KW_FLASH_SR_OPEN);
            CHECK(q.hit == nor_chip_protected(&nor_hw, 0x5000u, 1u) && q.hit == (w[0] <= 0x5000u && w[1] > 0x5000u) && q.sec_locked == 0u);
            n = nor_hw.count[0x06];
            if (w[1] != 0u) {
                CHECK(kw_flash_write(&nor, w[0], a, 4u) == KW_EPROT && kw_flash_write(&nor, w[1] - 4u, a, 4u) == KW_EPROT);
                CHECK(kw_flash_erase(&nor, w[0], 4096u) == KW_EPROT && nor_hw.count[0x06] == n);
            }
            if (w[0] >= 4096u) {
                CHECK(kw_flash_write(&nor, w[0] - 4u, a, 4u) == KW_OK && nor_hw.count[0x06] == n + 1u);
                CHECK(kw_flash_write(&nor, w[0] - 4u, a, 8u) == KW_EPROT);      /* across the border: its piece is refused */
            }
        }
    }
    CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK);
    n = nor_sr_commands();
    CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK && nor_sr_commands() == n);            /* there already: no wear */

    /* What the chip cannot do exactly. */
    r = (struct kw_flash_range){ 0x11000u, 0x2000u };
    CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_ERANGE && nor_sr_commands() == n);
    CHECK(r.off <= 0x11000u && r.off + r.len >= 0x13000u && kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_OK);
    CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK);
    r = (struct kw_flash_range){ 0u, 0x90000u };            /* the boot slots */
    if (mx())
        CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_EPERM && r.len == 0x90000u);
    else if (nor_hw.size >= 0x400000u)
        CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_VOLATILE) == KW_ERANGE && r.off == 0u && r.len == 0x100000u);

    /* Wrong questions. */
    n = nor_sr_commands();
    CHECK(protect(nor_hw.size, 4096u, KW_FLASH_PROT_STORED) == KW_EINVAL && protect(0u, nor_hw.size + 1u, KW_FLASH_PROT_STORED) == KW_EINVAL);
    CHECK(protect(0u, 0u, 0u) == KW_EINVAL && protect(0u, 0u, 3u) == KW_EINVAL && protect(0u, 0u, 0x0Du) == KW_EINVAL && protect(0u, 0u, 0x42u) == KW_EINVAL);
    CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_STORED) == KW_EINVAL && protect(0u, 4096u, KW_FLASH_PROT_STORED | KW_FLASH_PROT_ADD) == KW_ENOTSUP);
    CHECK(nor_sr_commands() == n);
    end(0);

    if (P->vol) {
        /* A volatile range in force, then a stored change of something else: the range stays and is not stored. */
        started(i);
        CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_OK);
        CHECK(protect(0x1000u, nor_hw.size - 0x1000u, KW_FLASH_PROT_VOLATILE) == KW_OK);
        CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_OK && nor_hw.one_time_sets == 1u);
        q = prot(0u, 0u);
        CHECK(q.range.off == 0x1000u && q.sec_locked == 1u);
        n = nor_sr_commands();
        CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_OK && nor_sr_commands() == n);
        power_and_start();
        q = prot(0u, 0u);
        CHECK(q.range.off == nor_hw.size / 2u && q.range.len == nor_hw.size / 2u);
        /* A volatile range, then the same range stored: it is written, although the chip shows it. */
        CHECK(protect(0u, nor_hw.size / 2u, KW_FLASH_PROT_VOLATILE) == KW_OK && protect(0u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_OK);
        power_and_start();
        q = prot(0u, 0u);
        CHECK(q.range.off == 0u && q.range.len == nor_hw.size / 2u);
        end(1);
    }
    /* At every start. */
    fresh(i);
    {
        static const uint32_t top[2] = { 0u, 0u }, odd[3] = { 0u, 4096u, 1u };
        uint32_t half[2] = { nor_hw.size / 2u, nor_hw.size / 2u }, off_grid[2] = { 0x3000u, 0x1000u };

        nor_conf.protect = half;
        nor_conf.n_protect = 2u;
        CHECK(nor_start_() == KW_OK && prot(0u, 0u).range.off == half[0]);
        n = nor_hw.sr_writes;
        CHECK(nor_start_() == KW_OK && nor_hw.sr_writes == n && prot(half[0], 1u).hit == 1u);       /* nothing stored again */
        nor_conf.protect = off_grid;
        CHECK(nor_start_() == KW_ERANGE);
        nor_conf.protect = odd;
        nor_conf.n_protect = 3u;
        CHECK(nor_start_() == KW_EINVAL);
        nor_conf.protect = top;
        nor_conf.n_protect = 2u;
        CHECK(nor_start_() == KW_OK && prot(0u, nor_hw.size).hit == 0u);
    }
    end(0);
}

/* ---- individual locks ---------------------------------------------------------------------------------- */
static uint32_t wrong_units(uint32_t lo, uint32_t hi, uint32_t lo2, uint32_t hi2)
{
    uint32_t k, wrong = 0;

    for (k = 0; k < nor_hw.size; k += 0x1000u)
        wrong += nor_chip_protected(&nor_hw, k, 1u) != ((k >= lo && k < hi) || (k >= lo2 && k < hi2));
    return wrong;
}
static void test_units(uint32_t i)
{
    struct kw_flash_range r;
    uint32_t size;

    started(i);
    size = nor_hw.size;
    if (!P->wps && !P->dpb) {
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_UNITS) == KW_ENOTSUP && seal(KW_FLASH_SEAL_UNITS) == KW_ENOTSUP);
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_RANGE) == KW_OK);
        end(0);
        return;
    }
    if (P->dpb) {
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_UNITS) == KW_EPERM);
        CHECK(seal(KW_FLASH_SEAL_UNITS) == KW_EPERM && nor_hw.count[0x68] == 0u);       /* this board has boot slots */
        CHECK(seal_slots(KW_FLASH_SEAL_UNITS) == KW_OK && seal(KW_FLASH_SEAL_UNITS) == KW_OK && nor_hw.count[0x68] == 1u);
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_RANGE) == KW_ENOTSUP);
    }
    CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_UNITS) == KW_OK);
    CHECK(prot(size / 2u, 1u).scheme == KW_FLASH_SCHEME_UNITS && prot(size / 2u, 1u).hit == 1u && wrong_units(0u, size, 0u, 0u) == 0u);
    CHECK(kw_flash_write(&nor, 0x30000u, a, 4u) == KW_EPROT && kw_flash_erase(&nor, 0x30000u, 0x10000u) == KW_EPROT);
    CHECK(protect(0x3000u, 0x2D000u, KW_FLASH_PROT_VOLATILE) == KW_OK && wrong_units(0x3000u, 0x30000u, 0u, 0u) == 0u);
    CHECK(protect(0x3000u, 0x1000u, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_REMOVE) == KW_OK && wrong_units(0x4000u, 0x30000u, 0u, 0u) == 0u);
    CHECK(kw_flash_write(&nor, 0x3FF0u, a, 16u) == KW_OK && kw_flash_write(&nor, 0x3FF0u, a, 17u) == KW_EPROT);
    r = (struct kw_flash_range){ 0x31000u, 0x1000u };
    CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_ADD) == KW_ERANGE && r.off == 0x30000u && r.len == 0x10000u);
    CHECK(protect(size - 0x2000u, 0x2000u, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_ADD) == KW_OK && wrong_units(0x4000u, 0x30000u, size - 0x2000u, size) == 0u);
    CHECK(prot(0x10000u, 0x10000u).hit == 1u && prot(0x40000u, 0x100000u).hit == 0u && prot(0x40000u, 0x100000u).range.len == 0u);
    CHECK(protect(0x1000u, size - 0x1000u, KW_FLASH_PROT_VOLATILE) == KW_OK && wrong_units(0x1000u, size, 0u, 0u) == 0u);     /* the larger side */
    CHECK(protect(0u, 0u, KW_FLASH_PROT_VOLATILE) == KW_OK && wrong_units(0u, 0u, 0u, 0u) == 0u);
    CHECK(protect(0u, size, KW_FLASH_PROT_STORED) == KW_ENOTSUP);
    end(P->dpb);
    nor_hw.stuck_unit = 0x50000u;                           /* a lock that does not take what it is told: read back, and said */
    CHECK(protect(0x40000u, 0x20000u, KW_FLASH_PROT_VOLATILE) == KW_EIO);
    CHECK(protect(0x40000u, 0x20000u, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_ADD) == KW_EIO);
    CHECK(protect(0x40000u, 0x10000u, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_REMOVE) == KW_OK);
    nor_hw.stuck_unit = 0u;
    CHECK(protect(0u, 0u, KW_FLASH_PROT_VOLATILE) == KW_OK);
    end(P->dpb);

    /* After power-up everything is locked, if the scheme is stored: kw,protect-at-start opens it. */
    if (P->wps) {
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_STORED | KW_FLASH_PROT_SCHEME_UNITS) == KW_OK);
        power_and_start();
    } else {
        nor_chip_power_cycle(&nor_hw);
    }
    CHECK(wrong_units(0u, size, 0u, 0u) == 0u);
    {
        static const uint32_t slots[2] = { 0u, 0x20000u };

        nor_conf.protect = slots;
        nor_conf.n_protect = 2u;
        CHECK(nor_start_() == KW_OK && wrong_units(0u, 0x20000u, 0u, 0u) == 0u);
    }
    if (P->wps)
        CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_STORED | KW_FLASH_PROT_SCHEME_RANGE) == KW_OK && prot(0u, size).hit == 0u);
    end(P->dpb);
}

/* ---- seals --------------------------------------------------------------------------------------------- */
static void test_seals(uint32_t i)
{
    uint32_t n, k, cycles;

    started(i);
    cycles = nor_hw.cycles;
    CHECK(kw_flash_seal(&nor, KW_FLASH_SEAL_SR_POWER, 0u) == KW_EINVAL && kw_flash_seal(&nor, KW_FLASH_SEAL_SEC(0), KW_FLASH_SEAL_KEY(KW_FLASH_SEAL_SEC(1))) == KW_EINVAL);
    CHECK(seal(0u) == KW_EINVAL && seal(5u) == KW_EINVAL && seal(0x20u) == KW_EINVAL);
    nor_conf.flags = 0u;
    for (k = 2; k <= 4u; k++)
        CHECK(seal(k) == KW_EPERM);
    CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_EPERM);
    nor_conf.flags = SPI_NOR_F_PERM | SPI_NOR_F_RO;
    CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_EPERM && nor_hw.cycles == cycles);
    nor_conf.flags = SPI_NOR_F_PERM;
    CHECK(seal(KW_FLASH_SEAL_SEC(3)) == KW_ENOTSUP);
    end(0);

    if (mx()) {
        CHECK(seal(KW_FLASH_SEAL_SR_POWER) == KW_ENOTSUP && seal(KW_FLASH_SEAL_SR_PERM) == KW_ENOTSUP && seal(KW_FLASH_SEAL_SEC(1)) == KW_ENOTSUP);
        CHECK(seal(KW_FLASH_SEAL_BOTTOM) == KW_OK && nor_hw.one_time_sets == 1u);
        n = nor_sr_commands();
        CHECK(seal(KW_FLASH_SEAL_BOTTOM) == KW_OK && nor_sr_commands() == n);
        CHECK(protect(0u, 0x100000u, KW_FLASH_PROT_STORED) == KW_OK && nor_chip_protected(&nor_hw, 0u, 1u) && !nor_chip_protected(&nor_hw, 0x100000u, 0x100000u));
        CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_ERANGE);
        end(1);
        return;
    }
    CHECK(seal(KW_FLASH_SEAL_BOTTOM) == KW_ENOTSUP);

    /* Until power-off, on a chip where the other bit of the pair is set already: 1, 1 would be for ever. */
    fresh(i);
    nor_hw.nv[0] = 0x80;
    nor_chip_power_cycle(&nor_hw);
    CHECK(nor_start_() == KW_OK && seal(KW_FLASH_SEAL_SR_POWER) == KW_OK && nor_hw.perm_locked == 0u && prot(0u, 0u).sr_lock == KW_FLASH_SR_POWER);
    CHECK(protect(0u, nor_hw.size, KW_FLASH_PROT_VOLATILE) == KW_EPROT && protect(0u, nor_hw.size, KW_FLASH_PROT_STORED) == KW_EPROT);
    n = nor_sr_commands();
    CHECK(seal(KW_FLASH_SEAL_SR_POWER) == KW_OK && nor_sr_commands() == n);
    if (P->perm)
        CHECK(seal(KW_FLASH_SEAL_SR_PERM) == KW_EPROT);
    power_and_start();
    CHECK(protect(0u, nor_hw.size, KW_FLASH_PROT_STORED) == KW_OK);
    end(0);

    /* The lock would freeze a protected boot slot. */
    CHECK(seal(KW_FLASH_SEAL_SR_POWER) == KW_EPERM && prot(0u, 0u).sr_lock == KW_FLASH_SR_OPEN);
    CHECK(protect(nor_hw.size - 0x8000u, 0x8000u, KW_FLASH_PROT_STORED) == KW_OK && seal(KW_FLASH_SEAL_SR_POWER) == KW_OK);
    power_and_start();
    CHECK(protect(0u, nor_hw.size, KW_FLASH_PROT_STORED) == KW_OK && seal_slots(KW_FLASH_SEAL_SR_POWER) == KW_OK);
    power_and_start();
    end(0);
    CHECK(seal(KW_FLASH_SEAL_SR_PERM) == (P->perm ? KW_EPERM : KW_ENOTSUP) && protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK);
    CHECK(seal(KW_FLASH_SEAL_SR_PERM) == (P->perm ? KW_OK : KW_ENOTSUP) && nor_hw.perm_locked == P->perm);
    if (P->perm)
        CHECK(prot(0u, 0u).sr_lock == KW_FLASH_SR_PERM && seal(KW_FLASH_SEAL_SR_PERM) == KW_OK);
    end(P->perm);
}

/* A seal of the status registers freezes what is in force: also a volatile range, over the lock, a reset of the CPU and a
 * power-off. This is the order of use: kw,protect-at-start is volatile, the seal comes later. */
static void test_seal_volatile(uint32_t i)
{
    uint32_t what, half[2], n, slot;
    static const uint32_t slots[4] = { 0u, 0x10000u, 0x20000u, 0x90000u };      /* the boot slots of the description */
    struct kw_flash_prot q;
    uint8_t now;

    if (mx())
        return;
    for (what = KW_FLASH_SEAL_SR_POWER; what <= (P->perm ? KW_FLASH_SEAL_SR_PERM : KW_FLASH_SEAL_SR_POWER); what++) {
        const uint8_t state = what == KW_FLASH_SEAL_SR_PERM ? KW_FLASH_SR_PERM : KW_FLASH_SR_POWER;

        fresh(i);
        half[0] = half[1] = nor_hw.size / 2u;
        nor_conf.protect = half;
        nor_conf.n_protect = 2u;
        CHECK(nor_start_() == KW_OK);
        if (P->w11)                                         /* a volatile setting that has nothing to do with it */
            CHECK(kw_flash_sreg(&nor, 3u | KW_FLASH_SREG_VOLATILE, 0x2020u, &now) == KW_OK);

        /* Another range than the one of every start: that start would find no way to set it. */
        CHECK(protect(0u, 0u, KW_FLASH_PROT_VOLATILE) == KW_OK);
        n = nor_hw.sr_writes;
        CHECK(seal(what) == KW_EPERM && seal_slots(what) == KW_EPERM && nor_hw.sr_writes == n && prot(0u, 0u).sr_lock == KW_FLASH_SR_OPEN);
        CHECK(protect(half[0], half[1], KW_FLASH_PROT_VOLATILE) == KW_OK);

        CHECK(seal(what) == KW_OK);
        q = prot(half[0], 1u);
        CHECK(q.range.off == half[0] && q.range.len == half[1] && q.hit == 1u && q.sr_lock == state && nor_hw.perm_locked == (what == KW_FLASH_SEAL_SR_PERM));
        CHECK(kw_flash_write(&nor, half[0], a, 4u) == KW_EPROT && kw_flash_write(&nor, half[0] - 4u, a, 4u) == KW_OK);
        CHECK(protect(0u, 0u, KW_FLASH_PROT_VOLATILE) == KW_EPROT && protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_EPROT);
        n = nor_hw.sr_writes;
        CHECK(protect(half[0], half[1], KW_FLASH_PROT_VOLATILE) == KW_OK && protect(half[0], half[1], KW_FLASH_PROT_STORED) == KW_OK);
        CHECK(seal(what) == KW_OK && nor_hw.sr_writes == n);

        CHECK(nor_start_() == KW_OK);                       /* the CPU alone was reset, or the system slept */
        q = prot(0u, 0u);
        CHECK(q.range.off == half[0] && q.range.len == half[1] && nor_hw.sr_writes == n);
        CHECK(q.sr_lock == (P->maker == 'G' && !P->perm ? KW_FLASH_SR_OPEN : state));       /* GD25Q64H: the reset pair ends it */
        power_and_start();
        q = prot(0u, 0u);
        CHECK(q.range.off == half[0] && q.range.len == half[1]);
        CHECK(q.sr_lock == (what == KW_FLASH_SEAL_SR_PERM ? KW_FLASH_SR_PERM : KW_FLASH_SR_OPEN));
        CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == (what == KW_FLASH_SEAL_SR_PERM ? KW_EPROT : KW_OK));
        end(what == KW_FLASH_SEAL_SR_PERM);
    }
    if (!P->wps)
        return;
    /* The same for individual locks that are in force only until the next reset. One boot slot is enough for a refusal. */
    started(i);
    CHECK(kw_flash_protect(&nor, NULL, KW_FLASH_PROT_VOLATILE | KW_FLASH_PROT_SCHEME_UNITS) == KW_OK);
    for (slot = 0; slot < 4u; slot++) {
        CHECK(protect(slots[slot], slot == 0u ? 0x1000u : 0x10000u, KW_FLASH_PROT_VOLATILE) == KW_OK);
        CHECK(seal(KW_FLASH_SEAL_SR_POWER) == KW_EPERM && prot(0u, 0u).sr_lock == KW_FLASH_SR_OPEN);
    }
    CHECK(protect(nor_hw.size / 2u, 0x10000u, KW_FLASH_PROT_VOLATILE) == KW_OK && seal(KW_FLASH_SEAL_SR_POWER) == KW_OK);
    q = prot(nor_hw.size / 2u, 1u);
    CHECK(q.scheme == KW_FLASH_SCHEME_UNITS && q.sr_lock == KW_FLASH_SR_POWER && q.hit == 1u && prot(0u, 0x10000u).hit == 0u);
    CHECK(nor_start_() == KW_OK && prot(0u, 0u).scheme == KW_FLASH_SCHEME_UNITS);
    end(0);
}

/* ---- security registers, unique ID --------------------------------------------------------------------- */
static void test_security(uint32_t i)
{
    struct kw_flash_info fi;
    uint32_t n, all, k, len;

    started(i);
    fi = info();
    n = fi.sec_size;
    all = n * fi.sec_count;
    len = all - 200u < 300u ? all - 200u : 300u;
    for (k = 0; k < sizeof a; k++)
        a[k] = (uint8_t)rnd();
    memset(nor_hw.count, 0, sizeof nor_hw.count);
    CHECK(sec_write(200u, a, len) == KW_OK && nor_hw.otp_mode == 0u);
    if (len == 300u)                                        /* 56 bytes to the end of the page, then 244 */
        CHECK(nor_hw.count[mx() ? 0x02 : 0x42] == 2u);
    memset(b, 0, sizeof b);
    CHECK(kw_flash_sec_read(&nor, 200u, b, len) == KW_OK && memcmp(a, b, len) == 0 && nor_hw.otp_mode == 0u);
    CHECK(nor_hw.sec[0][200] == a[0] && nor_hw.sec[(199u + len) / n][(199u + len) % n] == a[len - 1u]);
    CHECK(kw_flash_sec_read(&nor, all, b, 1u) == KW_EINVAL && kw_flash_sec_read(&nor, 0u, b, all + 1u) == KW_EINVAL);
    CHECK(kw_flash_sec_read(&nor, 0u, b, 0u) == KW_EINVAL && kw_flash_sec_read(&nor, 0u, NULL, 1u) == KW_EINVAL && kw_flash_sec_write(&nor, 0u, NULL, 1u) == KW_EINVAL);
    if (mx()) {
        CHECK(kw_flash_sec_erase(&nor, 0u, n) == KW_ENOTSUP);
    } else {
        CHECK(kw_flash_sec_erase(&nor, 1u, n) == KW_EINVAL && kw_flash_sec_erase(&nor, 0u, n - 1u) == KW_EINVAL);
        memset(nor_hw.sec[1], 0, sizeof nor_hw.sec[1]);
        CHECK(open_sec(0u) == KW_OK);
        CHECK(kw_flash_sec_erase(&nor, 0u, n) == KW_OK && nor_hw.sec[0][200] == 0xFF && nor_hw.sec[1][0] == 0u);
    }
    CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_OK && nor_hw.one_time_sets == 1u);
    k = nor_hw.count[0x06];
    CHECK(open_sec(0u) == KW_OK);
    CHECK(kw_flash_sec_write(&nor, 0u, a, 4u) == KW_EPROT && nor_hw.count[0x06] == k && nor_hw.otp_mode == 0u);
    if (all > n)
        CHECK(sec_write(n, a, 4u) == KW_OK && sec_write(n - 1u, a, 2u) == KW_EPROT);
    if (!mx())
        CHECK(sec_erase(0u, n) == KW_EPROT && sec_erase(0u, 2u * n) == KW_EPERM && sec_erase(n, n) == KW_OK);
    if (P->dc == 2u)
        CHECK((nor_hw.nv[1] & 0x10u) == 0u);                /* the bit above the lock bits of GD25Q16E is another one */
    CHECK(kw_flash_uid(&nor, b, 16u) == (P->uid ? KW_OK : KW_ENOTSUP));
    if (P->uid)
        CHECK(b[0] == 0xA0u && b[P->uid - 1u] == 0xA0u + P->uid - 1u && kw_flash_uid(&nor, b, P->uid - 1u) == KW_EINVAL && kw_flash_uid(&nor, NULL, 16u) == KW_EINVAL);
    end(1);
}

/* ---- third register, single commands ------------------------------------------------------------------- */
static void test_sreg(uint32_t i)
{
    uint8_t now = 0xEE;
    uint32_t reg = mx() ? 2u : 3u, mask = mx() ? 0x01u : 0x20u;
    int can = mx() ? !P->cr2 : P->w11, r;

    started(i);
    if (P->vol)
        CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_VOLATILE) == KW_OK);
    r = kw_flash_sreg(&nor, reg, mask << 8 | mask, &now);
    CHECK(r == (can ? KW_OK : !mx() && !P->cr31 ? KW_ENOTSUP : KW_EPERM));
    if (can)
        CHECK((now & mask) != 0u && (nor_hw.vv[reg - 1u] & mask) != 0u && kw_flash_sreg(&nor, reg, mask << 8, &now) == KW_OK && (now & mask) == 0u);
    if (P->vol) {
        CHECK(prot(0u, 0u).range.off == nor_hw.size / 2u);
        if (can) {
            CHECK(kw_flash_sreg(&nor, reg | KW_FLASH_SREG_VOLATILE, mask << 8 | mask, &now) == KW_OK && (now & mask) != 0u);
            power_and_start();
            CHECK(kw_flash_sreg(&nor, reg, 0u, &now) == KW_OK && (now & mask) == 0u);
        }
    } else {
        CHECK(kw_flash_sreg(&nor, 1u | KW_FLASH_SREG_VOLATILE, 0u, &now) == KW_ENOTSUP);
    }
    CHECK(kw_flash_sreg(&nor, 1u, 0u, &now) == KW_OK && now == nor_hw.vv[0]);
    CHECK(kw_flash_sreg(&nor, 1u, 0x8080u, &now) == KW_EPERM && kw_flash_sreg(&nor, 2u, mx() ? 0x0808u : 0x0202u, &now) == KW_EPERM);
    CHECK(kw_flash_sreg(&nor, 0u, 0u, &now) == KW_EINVAL && kw_flash_sreg(&nor, 4u, 0u, &now) == KW_EINVAL && kw_flash_sreg(&nor, 1u, 0x0102u, &now) == KW_EINVAL);
    CHECK(kw_flash_sreg(&nor, 0x201u, 0u, &now) == KW_EINVAL && kw_flash_sreg(&nor, 1u, 0x10000u, &now) == KW_EINVAL && kw_flash_sreg(&nor, 1u, 0u, NULL) == KW_EINVAL);
    end(0);

    /* One status read is wrong at the wrong moment: nothing may be written from it. */
    started(i);
    for (r = 0; r < 60; r++) {
        uint32_t how = (r & 1) != 0 && P->vol ? KW_FLASH_PROT_VOLATILE : KW_FLASH_PROT_STORED;

        nor_hw.misread = 1u + (uint32_t)r / 2u % 12u;
        (void)protect(nor_hw.size / 2u, nor_hw.size / 2u, how);
        (void)protect(0u, 0u, how);
        nor_hw.misread = 0u;
        CHECK(nor_hw.one_time_sets == 0u && nor_hw.perm_locked == 0u && nor_hw.violations == 0u);
        CHECK(protect(0u, 0u, how) == KW_OK);
    }
    /* ... or wrong for a while, the same way each time: a lock bit that nobody has set. */
    nor_hw.noise[1] = (uint8_t)(mx() ? 0x08u : 1u << P->lb0);
    r = (int)nor_sr_commands();
    CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) != KW_OK && (int)nor_sr_commands() == r);
    CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_VOLATILE) == (P->vol ? KW_EIO : KW_ENOTSUP) && (int)nor_sr_commands() == r);
    nor_hw.noise[1] = 0;
    CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_OK);
    end(0);
}

static void test_cmd(uint32_t i)
{
    struct kw_flash_cmd c = { .opcode = 0x9F, .data = b, .len = 3u };
    static const uint8_t never[] = {                        /* a mode, a volatile protection, a lock, a status register ... */
        0x01, 0x11, 0x2C, 0x2F, 0x31, 0x35, 0x38, 0x42, 0x50, 0x66, 0x68, 0x77, 0x99, 0xB1, 0xB7, 0xB9, 0xC0,
        0x06, 0x44, 0x60, 0xC7,                             /* the write enable, a security register, the whole chip */
    };
    uint32_t k, n;

    started(i);
    n = nor_hw.cycles;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EPERM && kw_flash_cmd(&nor, NULL) == KW_EINVAL && nor_hw.cycles == n);
    nor_conf.user_ops = 0x209F0500u;
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK && memcmp(b, P->id, 3) == 0);
    kw_guard_code[0] = (uintptr_t)b + 2u;                   /* the answer would reach into the running firmware */
    kw_guard_code[1] = (uintptr_t)b + 9u;
    n = nor_hw.count[0x9F];
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL && nor_hw.count[0x9F] == n);
    c.len = 2u;
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK);
    c.len = 3u;
    kw_guard_code[0] = kw_guard_code[1] = 0u;
    c.data = NULL;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL);
    c.opcode = 0u;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EPERM);
    c = (struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = 0x7000u, .flags = KW_FLASH_CMD_WREN };
    nor_array[0x7123] = 0;
    memset(nor_hw.count, 0, sizeof nor_hw.count);
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK && nor_array[0x7123] == 0xFF && nor_hw.count[0x06] == 1u && !nor_chip_busy(&nor_hw));
    /* Behind the end of the chip. The chip does not look at the high address bits: it would erase another sector. */
    memset(nor_array, 0, 0x8000u);
    n = nor_hw.cycles;
    c.addr = nor_hw.size;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL);
    c.addr = nor_hw.size + 0x7000u;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL);
    c.addr = 0x1007000u;                                    /* the fourth byte would not even be sent */
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL);
    c = (struct kw_flash_cmd){ .opcode = 0x05, .addr_len = 3u, .addr = nor_hw.size - 2u, .data = b, .len = 3u };
    CHECK(kw_flash_cmd(&nor, &c) == KW_EINVAL && nor_hw.cycles == n && nor_array[0] == 0 && nor_array[0x7123] == 0);
    c = (struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = 0x7000u, .flags = KW_FLASH_CMD_WREN };
    c.dummy = SPI_WORLD_IS_Q(3) ? 32u : 3u;                 /* the controller cannot: no write enable is left behind */
    CHECK(kw_flash_cmd(&nor, &c) == KW_ENOTSUP && nor_hw.count[0x06] == 1u && nor_hw.wel == 0u);
    c.dummy = 0u;
    c.flags = KW_FLASH_CMD_WREN | KW_SPI_MEM_CHECK;
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK && nor_hw.count[0x06] == 1u && nor_hw.count[0x20] == 1u);
    c.flags = KW_FLASH_CMD_WREN;
    nor_conf.flags |= SPI_NOR_F_RO;
    CHECK(kw_flash_cmd(&nor, &c) == KW_EPERM && nor_hw.count[0x06] == 1u);
    nor_conf.flags = 0u;
    n = nor_hw.cycles;
    for (k = 0; k < sizeof never; k++) {
        nor_conf.user_ops = never[k];
        c = (struct kw_flash_cmd){ .opcode = never[k] };
        CHECK(kw_flash_cmd(&nor, &c) == KW_EPERM);
    }
    CHECK(nor_hw.cycles == n);
    end(0);

    /* A command that sets the chip to work without saying so: the write enable is left over from the one before. */
    started(i);
    nor_conf.user_ops = 0x209Fu;
    nor_array[0] = 0x5A;
    c = (struct kw_flash_cmd){ .opcode = 0x9F, .data = b, .len = 3u, .flags = KW_FLASH_CMD_WREN };
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK && nor_hw.wel == 1u);
    c = (struct kw_flash_cmd){ .opcode = 0x20, .addr_len = 3u, .addr = 0x7000u };
    CHECK(kw_flash_cmd(&nor, &c) == KW_OK && nor_chip_busy(&nor_hw));
    b[0] = 0;
    CHECK(kw_flash_read(&nor, 0u, b, 1u) == KW_ETIMEOUT && b[0] == 0u);      /* not FFh and KW_OK */
    kw_sim_time_advance(1000000);
    CHECK(kw_flash_read(&nor, 0u, b, 1u) == KW_OK && b[0] == 0x5A);
    n = nor_hw.count[0x05];
    CHECK(kw_flash_read(&nor, 0u, b, 1u) == KW_OK && nor_hw.count[0x05] == n);      /* looked at once */
    end(0);
}

/* One status read is wrong while a register is stored: the call fails, and the chip may hold the new value. Whatever is asked
 * for next, the same again or the opposite, is what the chip holds after a power-off when that call has said KW_OK. */
#define READS 40u
#if KW_DT_CLASS_DMA > 0 || SPI_WORLD_IS_Q(3)            /* another controller moves the same bytes: a sample is enough */
#define STEP  4u
#else
#define STEP  1u
#endif
static void test_after_failure(uint32_t i)
{
    uint32_t n, opposite, what, failed[3] = { 0u, 0u, 0u }, h;
    struct kw_flash_prot q;
    int r;

    for (n = 1; n <= READS; n += STEP) {
        for (opposite = 0; opposite < 2u; opposite++) {
            started(i);
            h = nor_hw.size / 2u;
            nor_hw.seed = n;
            nor_hw.misread = n;
            nor_array[7] = 0x3C;
            r = protect(h, h, KW_FLASH_PROT_STORED);
            failed[0] += r != KW_OK;
            nor_hw.misread = 0u;
            /* Some chips clear the quad enable bit on the way: that must not reach the data. */
            CHECK(kw_flash_read(&nor, 7u, b, 1u) == KW_OK && b[0] == 0x3C && (r != KW_OK || info().lines_rd == lines(4, 0)));
            r = opposite != 0u ? protect(0u, 0u, KW_FLASH_PROT_STORED) : protect(h, h, KW_FLASH_PROT_STORED);
            CHECK(r == KW_OK && info().lines_rd == lines(4, 0) && info().lines_wr == lines(4, 1));
            CHECK(kw_flash_read(&nor, 7u, b, 1u) == KW_OK && b[0] == 0x3C);
            power_and_start();
            q = prot(0u, 0u);
            CHECK(q.range.len == (opposite != 0u ? 0u : h));
            end(0);
            if (!P->vol)
                continue;
            started(i);                                     /* the same with a volatile one: nothing is stored for good */
            nor_hw.seed = n;
            nor_hw.misread = n;
            r = protect(h, h, KW_FLASH_PROT_VOLATILE);
            nor_hw.misread = 0u;
            CHECK(kw_flash_read(&nor, 7u, b, 1u) == KW_OK && b[0] == 0x3C);
            r = protect(h, opposite != 0u ? 0u : h, KW_FLASH_PROT_VOLATILE);
            CHECK(r == KW_OK && info().lines_rd == lines(4, 0) && prot(0u, 0u).range.len == (opposite != 0u ? 0u : h));
            power_and_start();
            CHECK(prot(0u, 0u).range.len == 0u && info().lines_rd == lines(4, 0));
            end(0);
        }
        /* A lock: the retry finds it or sets it, and the registers can be changed afterwards. */
        started(i);
        nor_hw.seed = n;
        nor_hw.misread = n;
        failed[1] += seal(KW_FLASH_SEAL_SEC(0)) != KW_OK;
        nor_hw.misread = 0u;
        CHECK(nor_hw.one_time_sets <= 1u);
        if (nor_hw.one_time_sets != 0u && (n & 1u) != 0u)
            CHECK(protect(h, h, KW_FLASH_PROT_STORED) == KW_OK && protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK);
        CHECK(seal(KW_FLASH_SEAL_SEC(0)) == KW_OK && prot(0u, 0u).sec_locked == 1u);
        CHECK(protect(h, h, KW_FLASH_PROT_STORED) == KW_OK);
        power_and_start();
        CHECK(prot(0u, 0u).range.off == h && prot(0u, 0u).sec_locked == 1u);
        end(1);
        if (mx())
            continue;
        what = P->perm && (n & 1u) != 0u ? KW_FLASH_SEAL_SR_PERM : KW_FLASH_SEAL_SR_POWER;
        started(i);
        CHECK(protect(h, h, KW_FLASH_PROT_VOLATILE) == KW_OK);
        nor_hw.seed = n;
        nor_hw.misread = n;
        failed[2] += seal(what) != KW_OK;
        nor_hw.misread = 0u;
        CHECK(prot(0u, 0u).range.off == h);
        CHECK(seal(what) == KW_OK && prot(0u, 0u).range.off == h);
        CHECK(protect(h, h, KW_FLASH_PROT_STORED) == KW_OK && protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_EPROT);
        power_and_start();
        CHECK(prot(0u, 0u).range.off == h);
        CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == (what == KW_FLASH_SEAL_SR_PERM ? KW_EPROT : KW_OK));
        end(what == KW_FLASH_SEAL_SR_PERM);
    }
    CHECK(failed[0] >= 8u / STEP && (mx() || (failed[1] >= 4u / STEP && failed[2] >= 4u / STEP)));
}

/* ---- the numbers of the table --------------------------------------------------------------------------- */
/* As slow as the data sheet allows, seen by a caller that cannot sleep and therefore waits exactly as long as it means to: no
 * command is given up. And no clock is asked for that the chip does not take. */
static void test_numbers(uint32_t i)
{
    const struct spi_nor_family *f;
    uint32_t n;

    fresh(i);
    nor_conf.max_hz = 200000000u;                           /* the board and the controller take everything */
    CHECK(nor_start_() == KW_OK);
    f = nor_priv.fam;
    n = lines(4, 0) != 1u ? P->mhz4 : P->mhz;
    CHECK(f->mhz == P->mhz && f->mhz4 == P->mhz4 && nor_priv.spi.hz == n * 1000000u);
    nor_conf.rx_width = nor_conf.tx_width = 1u;
    CHECK(nor_start_() == KW_OK && nor_priv.spi.hz == P->mhz * 1000000u);

    started(i);
    if (P->max_w != 0u) {
        CHECK(f->t_w >= P->max_w && f->t_pp * 1000u >= P->max_pp_us && f->t_4k * 10u >= P->max_4k && f->t_64k * 100u >= P->max_64k);
        CHECK(info().ms_erase_4k >= P->max_4k && info().ms_erase_64k >= P->max_64k);
    }
    kw_stub_reset();                                        /* as before the scheduler: a pause is no longer than asked for */
    for (n = 0; n < 2u; n++) {
        nor_hw.t_w = n == 0u ? f->t_w * 1000u - 200u : P->max_w * 1000u;
        nor_hw.t_pp = n == 0u ? f->t_pp * 1000u - 200u : P->max_pp_us;
        nor_hw.t_4k = n == 0u ? f->t_4k * 10000u - 200u : P->max_4k * 1000u;
        nor_hw.t_64k = n == 0u ? f->t_64k * 100000u - 200u : P->max_64k * 1000u;
        if (n != 0u && P->max_w == 0u)
            break;
        CHECK(protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED) == KW_OK && protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK);
        CHECK(kw_flash_write(&nor, 0x100u, a, 4u) == KW_OK && kw_flash_erase(&nor, 0u, 0x1000u) == KW_OK && kw_flash_erase(&nor, 0x10000u, 0x10000u) == KW_OK);
    }
    kw_stub_start();
    end(0);
}

/* ---- a chip that fails, a chip that hangs -------------------------------------------------------------- */
static void test_failure(uint32_t i)
{
    uint32_t k, lost = 0;
    int r, says = P->fail2 || mx();

    started(i);
    nor_hw.fail_next = 1;
    CHECK(kw_flash_write(&nor, 0x100u, a, 16u) == (says ? KW_EIO : KW_OK) && kw_flash_write(&nor, 0x100u, a, 16u) == KW_OK);
    nor_hw.fail_next = 1;
    CHECK(kw_flash_erase(&nor, 0u, 4096u) == (says ? KW_EIO : KW_OK) && kw_flash_erase(&nor, 0u, 4096u) == KW_OK);
    nor_hw.no_wel = 1;
    memset(nor_hw.count, 0, sizeof nor_hw.count);
    CHECK(kw_flash_write(&nor, 0u, a, 16u) == KW_EIO && kw_flash_erase(&nor, 0u, 4096u) == KW_EIO);
    CHECK(nor_hw.count[0x02] + nor_hw.count[0x32] + nor_hw.count[0x38] + nor_hw.count[0x20] == 0u);
    end(0);
    if (!mx())
        return;
    /* The controller loses one command of an operation on the OTP area, the way back included: a later read gives the
     * array, never the bytes of the OTP area. */
    for (k = 0; k < 24u; k++) {
        started(i);
        nor_array[0] = 0x5A;
        nor_hw.sec[0][0] = 0x77;
        spi_hw[3].lose = 1u + k / 2u;
        r = (k & 1u) ? kw_flash_sec_read(&nor, 0u, b, 8u) : sec_write(8u, a, 8u);
        CHECK(r == (spi_hw[3].lose == 0u ? KW_ETIMEOUT : KW_OK));
        lost += spi_hw[3].lose == 0u;
        spi_hw[3].lose = 0;
        r = kw_flash_read(&nor, 0u, b, 1u);                 /* the chip may still be programming: then no data */
        CHECK(r == KW_ETIMEOUT || (r == KW_OK && b[0] == 0x5A));
        kw_sim_time_advance(1000);
        CHECK(kw_flash_read(&nor, 0u, b, 1u) == KW_OK && b[0] == 0x5A && nor_hw.otp_mode == 0u);
        end(0);
    }
    CHECK(lost >= 10u);
}

/* ---- random calls -------------------------------------------------------------------------------------- */
static void test_random(uint32_t i)
{
    struct kw_flash_info fi;
    struct kw_flash_range r;
    struct kw_flash_cmd c;
    uint32_t k, v, len;
    uint8_t now;

    started(i);
    fi = info();
    nor_hw.t_4k = nor_hw.t_64k = nor_hw.t_w = nor_hw.t_pp = 50;
    nor_conf.user_ops = 0x31351168u ^ rnd32();
    for (k = 0; k < RANDOM_CALLS; k++) {
        r.off = (rnd() & 1u) ? 0u : rnd32() & 0x1FFFFFFu & ((rnd() & 1u) ? 0xFFFF0000u : 0xFFFFFFFFu);
        r.len = (rnd32() & 0x1FFFFFFu) >> rnd() % 24u;
        len = rnd() % 600u;
        nor_hw.misread = (rnd() & 15u) == 0u ? 1u + rnd() % 6u : 0u;
        switch (rnd() % 9u) {
        case 0: case 1: (void)kw_flash_protect(&nor, &r, rnd() & 0x7Fu); break;
        case 2: (void)kw_flash_sreg(&nor, rnd() % 6u | (rnd() & 0x100u), rnd() & 0xFFFFu, &now); break;
        case 3: (void)kw_flash_seal(&nor, rnd() % 32u, rnd32()); break;
        case 4:
            if ((rnd() & 7u) != 0u)
                (void)open_sec(rnd() % 4u);
            (void)kw_flash_sec_write(&nor, rnd() % 4096u, a, len);
            break;
        case 5: (void)kw_flash_write(&nor, r.off, a, len); break;
        case 6:
            v = nor_hw.violations;
            c = (struct kw_flash_cmd){ (uint8_t)rnd(), (uint8_t)(rnd() & 3u), 0, (uint8_t)(rnd() & 0x90u), 0u, b, 1u };
            (void)kw_flash_cmd(&nor, &c);
            kw_sim_violations -= nor_hw.violations - v;     /* the user may send nonsense */
            nor_hw.violations = v;
            break;
        case 7: (void)sec_erase(rnd() % 4u * fi.sec_size, fi.sec_size); break;
        default: (void)kw_flash_read(&nor, r.off, b, len); break;
        }
    }
    CHECK(nor_hw.one_time_sets == 0u && nor_hw.perm_locked == 0u && nor_buses_free() && ((mx() ? nor_hw.nv[0] >> 5 : nor_hw.nv[1]) & 2u) != 0u);
}

/* ---- the CPU is reset in the middle ---------------------------------------------------------------------- */
#define IMAGE 0x300000u                                     /* what the ROM code reads: not touched by the operations */
enum { CUT_READ, CUT_PROGRAM, CUT_ERASE, CUT_QUAD_ENABLE, CUT_PROTECT, CUT_SEAL, CUT_SEC, CUTS };

static void cut_operation(uint32_t what)
{
    switch (what) {
    case CUT_READ:        (void)kw_flash_read(&nor, IMAGE + 0x5A5A0u, b, 8u); break;
    case CUT_PROGRAM:     (void)kw_flash_write(&nor, 0x1000u, a, 5u); break;
    case CUT_ERASE:       (void)kw_flash_erase(&nor, 0x2000u, 4096u); break;
    case CUT_QUAD_ENABLE: (void)nor_start_(); break;
    case CUT_PROTECT:     (void)protect(nor_hw.size / 2u, nor_hw.size / 2u, KW_FLASH_PROT_STORED); break;
    case CUT_SEAL:        (void)seal(KW_FLASH_SEAL_SEC(0)); break;
    default:              (void)sec_write(0u, a, 4u); break;
    }
}

static void rom_command(uint8_t op)
{
    if (!nor_hw.selected)                                   /* the chip select was held low: the cycle goes on */
        nor_hw.pins.select(&nor_hw.pins, 1, 0u, 1000000u);
    (void)nor_chip_byte(&nor_hw, op);
}
static void rom_release(void) { nor_hw.pins.select(&nor_hw.pins, 0, 0u, 0u); }

/* The read of the ROM code (boot contract 3.2): ABh, 1 ms, 66h, 99h, 05h until ready, 03h; one line. Written here again. */
static int rom_reads(uint32_t addr, const uint8_t *want, uint32_t n)
{
    uint32_t i, polls;
    uint8_t sr = 1;
    int ok = 1;

    rom_command(0xAB); rom_release();
    kw_sim_time_advance(1000);
    rom_command(0x66); rom_release();
    rom_command(0x99); rom_release();
    for (polls = 0; polls < 2000u && (sr & 1u) != 0u; polls++) {
        kw_sim_time_advance(500);
        rom_command(0x05);
        sr = nor_chip_byte(&nor_hw, 0xFF);
        rom_release();
    }
    rom_command(0x03);
    (void)nor_chip_byte(&nor_hw, (uint8_t)(addr >> 16));
    (void)nor_chip_byte(&nor_hw, (uint8_t)(addr >> 8));
    (void)nor_chip_byte(&nor_hw, (uint8_t)addr);
    for (i = 0; i < n; i++)
        ok &= nor_chip_byte(&nor_hw, 0xFF) == want[i];
    rom_release();
    return ok;
}

static void test_cut(uint32_t i)
{
    uint32_t what, n, k, total, works, low, step, runs = 0, once, status_cut, w[2], torn[CUTS] = { 0u };
    struct kw_flash_prot q;

    for (n = 0; n < 32u; n++)
        a[n] = (uint8_t)rnd();
    for (what = 0; what < CUTS; what++) {
        fresh(i);
        if (what != CUT_QUAD_ENABLE)
            CHECK(nor_start_() == KW_OK);
        nor_hw.cut = 0x40000000u;                           /* how many clocks has the operation? */
        cut_operation(what);
        total = 0x40000000u - nor_hw.cut;
        fresh(i);
        if (what != CUT_QUAD_ENABLE)
            CHECK(nor_start_() == KW_OK);
        nor_hw.cut_work = 1000u;                            /* and how many programs, erases and status writes? */
        cut_operation(what);
        works = 1000u - nor_hw.cut_work;
        step = total > 800u ? 3u : 1u;
        for (n = 1; n <= total; n += step) {
            for (low = 0; low < 2u; low++) {
                fresh(i);
                memcpy(nor_array + IMAGE, a, 32);
                if (what != CUT_QUAD_ENABLE)
                    CHECK(nor_start_() == KW_OK);
                nor_hw.cut = n;
                nor_hw.cut_low = (uint8_t)low;
                cut_operation(what);
                nor_chip_reboot(&nor_hw);
                status_cut = low && nor_hw.selected && (nor_hw.op == 0x01 || nor_hw.op == 0x31 || nor_hw.op == 0x11);
                CHECK(rom_reads(IMAGE, a, 32u));
                once = nor_hw.one_time_sets;
                CHECK(status_cut || once <= (what == CUT_SEAL));
                runs++;
            }
        }
        /* Power goes while the chip works, in each of its writes, with every kind of damage. The image is somewhere else. */
        for (n = 1; n <= works; n++) {
            for (k = 0; k < 40u; k += STEP) {
                fresh(i);
                memcpy(nor_array + IMAGE, a, 32);
                memset(nor_array + 0x1000u, 0xFF, 0x2000u);
                if (what != CUT_QUAD_ENABLE)
                    CHECK(nor_start_() == KW_OK);
                nor_hw.cut_work = n;
                cut_operation(what);
                CHECK(nor_hw.dead != 0u);
                nor_hw.tear = k / STEP & 3u;
                nor_hw.seed = 1000u * n + k;
                nor_chip_power_cycle(&nor_hw);
                torn[what] += nor_hw.torn_array + nor_hw.torn_sr;
                CHECK(nor_start_() == KW_OK && kw_flash_read(&nor, IMAGE, b, 32u) == KW_OK && memcmp(a, b, 32) == 0);
                q = prot(0u, 0u);
                nor_chip_range(&nor_hw, 1, w);
                CHECK(q.range.off == w[0] && q.range.len == w[1] - w[0] && nor_hw.one_time_sets <= (what == CUT_SEAL));
                CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK && prot(0u, nor_hw.size).hit == 0u && info().lines_rd == lines(4, 0));
                CHECK(kw_sim_violations == 0u);
                runs++;
            }
        }
        CHECK(works != 0u || what == CUT_READ);
        CHECK(torn[what] == (what == CUT_READ || what == CUT_SEC || (what == CUT_SEAL && mx()) ? 0u : 40u / STEP * works));
        /* And at any clock. */
        for (n = 1; n <= total; n += what == CUT_QUAD_ENABLE || what == CUT_PROTECT ? step : 7u * step) {
            fresh(i);
            if (what != CUT_QUAD_ENABLE)
                CHECK(nor_start_() == KW_OK);
            nor_hw.cut = n;
            cut_operation(what);
            nor_hw.tear = n & 3u;
            nor_hw.seed = n;
            nor_chip_power_cycle(&nor_hw);
            CHECK(nor_start_() == KW_OK);
            q = prot(0u, 0u);
            nor_chip_range(&nor_hw, 1, w);
            CHECK(q.range.off == w[0] && q.range.len == w[1] - w[0] && nor_hw.one_time_sets <= (what == CUT_SEAL));
            CHECK(protect(0u, 0u, KW_FLASH_PROT_STORED) == KW_OK && prot(0u, nor_hw.size).hit == 0u && info().lines_rd == lines(4, 0));
            CHECK(kw_sim_violations == 0u);
            runs++;
        }
    }
    printf("%-12s %u cuts, %u of a program, an erase or a status write at work\n", P->name, runs,
           torn[CUT_PROGRAM] + torn[CUT_ERASE] + torn[CUT_QUAD_ENABLE] + torn[CUT_PROTECT] + torn[CUT_SEAL]);
}

/* ---- what the driver does not know ---------------------------------------------------------------------- */
static void test_unknown(void)
{
    struct kw_flash_info fi;
    struct kw_flash_range r = { 0u, 4096u };
    struct kw_flash_prot q = { 0 };
    uint8_t v;

    P = &nor_chip_parts[nor_chip_find("old-256K")];         /* the ID tells the size */
    nor_world(&kw_dev_spi3, nor_chip_find("old-256K"));
    CHECK(nor_start_() == KW_OK);
    fi = info();
    CHECK(fi.size == 262144u && fi.caps == KW_FLASH_CAP_UNKNOWN && fi.part == 0u && fi.lines_rd == 1u && fi.lines_wr == 1u && fi.sec_count == 0u);
    CHECK(fi.erase_min == 4096u && fi.ms_erase_4k == 400u && fi.ms_erase_64k == 400u);
    CHECK(kw_flash_write(&nor, 250u, a, 700u) == KW_OK && kw_flash_read(&nor, 250u, b, 700u) == KW_OK && memcmp(a, b, 700) == 0);
    CHECK(nor_hw.count[0x02] == 4u && nor_hw.count[0x03] == 1u);
    CHECK(kw_flash_erase(&nor, 0u, 0x10000u) == KW_OK && nor_hw.count[0x20] == 16u && nor_array[300] == 0xFF);
    CHECK(kw_flash_protect(&nor, &r, KW_FLASH_PROT_STORED) == KW_ENOTSUP && kw_flash_protection(&nor, &q) == KW_ENOTSUP);
    CHECK(kw_flash_sreg(&nor, 1u, 0u, &v) == KW_ENOTSUP && seal(KW_FLASH_SEAL_SR_POWER) == KW_ENOTSUP && seal(KW_FLASH_SEAL_SEC(0)) == KW_ENOTSUP);
    CHECK(seal(KW_FLASH_SEAL_UNITS) == KW_ENOTSUP && seal(KW_FLASH_SEAL_BOTTOM) == KW_ENOTSUP);
    CHECK(kw_flash_sec_read(&nor, 0u, b, 1u) == KW_ENOTSUP && kw_flash_uid(&nor, b, 16u) == KW_ENOTSUP);
    CHECK(kw_flash_cmd(&nor, &(struct kw_flash_cmd){ .opcode = 0x9F, .data = b, .len = 3u }) == KW_ENOTSUP);
    end(0);
    nor_conf.flags = SPI_NOR_F_FAST_READ;
    CHECK(nor_start_() == KW_OK && kw_flash_read(&nor, 0u, b, 4u) == KW_OK && nor_hw.count[0x0B] == 1u);
    nor_conf.size = 512u << 10;                             /* the board says more than the chip has */
    CHECK(nor_start_() == KW_EINVAL);
    nor_conf.size = 128u << 10;
    CHECK(nor_start_() == KW_OK && info().size == 262144u);
    end(0);

    nor_world(&kw_dev_spi3, nor_chip_find("odd-sfdp"));     /* the ID says nothing, the chip has a table */
    CHECK(nor_start_() == (KW_CFG_SPI_NOR_SFDP ? KW_OK : KW_EINVAL));
    if (KW_CFG_SPI_NOR_SFDP)
        CHECK(info().size == 4u << 20 && kw_flash_erase(&nor, 0u, 4096u) == KW_OK);
    end(0);
    nor_world(&kw_dev_spi3, nor_chip_find("odd-mute"));     /* ... and this one has none: the node must tell */
    CHECK(nor_start_() == KW_EINVAL);
    nor_conf.size = 4u << 20;
    CHECK(nor_start_() == KW_OK && info().size == 4u << 20 && kw_flash_write(&nor, 0u, a, 4u) == KW_OK);
    end(0);
    nor_world(&kw_dev_spi3, nor_chip_find("big-32M"));      /* refused, not cut */
    CHECK(nor_start_() == KW_ENOTSUP);
    end(0);
    nor_world(&kw_dev_spi3, nor_chip_find("W25Q64JV-IM"));  /* another part than the board says */
    nor_conf.part = KW_NOR_GD25Q64E;
    CHECK(nor_start_() == KW_ENODEV);
    nor_conf.part = 200u;
    CHECK(nor_start_() == KW_ENODEV && nor_sr_commands() == 0u);
    end(0);
}

/* A continuous read that other software left behind: the first cycle of the probe ends it. */
static void test_left_behind(uint32_t i)
{
    uint32_t v;

    fresh(i);
    nor_hw.nv[mx() ? 0 : 1] = mx() ? 0x40 : 0x02;
    nor_hw.vv[mx() ? 0 : 1] = mx() ? 0x40 : 0x02;
    nor_hw.continuous = 1;
    CHECK(nor_start_() == KW_OK && info().part == P->kw_part);
    kw_sim_violations = 0;                                  /* that cycle is no EBh of the driver: the pins collide in it */
    nor_hw.violations = 0;
    CHECK(kw_flash_read(&nor, 0u, b, 4u) == KW_OK);
    end(0);
    if (P->vol) {                                           /* a volatile protection of the run before a CPU-only reset */
        started(i);
        CHECK(protect(0u, nor_hw.size, KW_FLASH_PROT_VOLATILE) == KW_OK);
        v = nor_hw.sr_writes;
        CHECK(nor_start_() == KW_OK && prot(0u, nor_hw.size).hit == 0u && nor_hw.sr_writes == v);
        end(0);
    }
}

int main(void)
{
    static const char *const cut[] = { "W25Q64JV-IM", "GD25Q64E", "GD25LQ128E", "P25Q32SH", "MX25L6433F", "MX25R6435F" };
    uint32_t i;

    for (i = 0; i < nor_chip_nparts && nor_chip_parts[i].maker != 0; i++) {
        P = &nor_chip_parts[i];
        test_array(&kw_dev_spi3, i, 4);
        if (i % 4u == 0u) {
            test_array(&kw_dev_spi0, i, 4);
            test_array(&kw_dev_spi0, i, 2);
            test_array(&kw_dev_spi1, i, 4);                 /* the controller decides, the devicetree is the same */
            test_array(&kw_dev_spi2, i, 4);
        }
        test_quad(i);
        test_protect(i);
        test_units(i);
        test_seals(i);
        test_seal_volatile(i);
        test_after_failure(i);
        test_numbers(i);
        test_security(i);
        test_sreg(i);
        test_cmd(i);
        test_failure(i);
        test_left_behind(i);
        test_random(i);
    }
    test_unknown();
    for (i = 0; i < sizeof cut / sizeof cut[0]; i++) {
        P = &nor_chip_parts[nor_chip_find(cut[i])];
        test_cut(nor_chip_find(cut[i]));
    }
    printf("%d cores, %d checks, %d failures\n", KW_CFG_NUM_CORES, checks, failures);
    return failures != 0;
}
