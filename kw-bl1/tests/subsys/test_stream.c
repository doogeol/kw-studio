/* kw-bl1 host tests T12: BL1's own recovery stream (contract 3.3): the sender of the model gives 512 bytes for each '?'.
 * kw-bl1 호스트 테스트 T12는 BL1 자체 복구 스트림을 검사한다(규약 3.3). 모델 송신자가 '?'마다 512바이트를 준다. */
#include "host.h"

static uint8_t file[0x1000 + 2048];

/* An image file in the UART, storage empty. The image lies in slot 3 of the NOR only to be built there.
 * UART에 이미지 파일이 있고 저장장치는 비어 있다. NOR의 slot 3은 이미지를 만들 때만 쓴다. */
static struct img file_image(uint32_t size, uint32_t sig_size)
{
    struct img im = good_image(7);

    im.size = size;
    im.sig_size = sig_size;
    put_image(3, 3, &im);
    memcpy(file, slot_ptr(3, 3), sizeof(file));
    erase_slot(3, 3);
    uart_k.file = file;
    uart_k.len = 0x1000 + ((size + 511u) & ~511u) + ((sig_size + 511u) & ~511u);
    return im;
}

static void started_by_stream(uint32_t medium)
{
    expect_start(0, 4);
    CHECK(!medium_cur(), "a completed stream stayed open");
    CHECK(share()->medium == medium, "medium %u, expected %u", share()->medium, medium);
    CHECK(uart_out[uart_out_n - 1] == 'K', "the last byte sent is not 'K'");
    CHECK(!ev_count(EV_WRITE, 0), "a write to storage");
}

static void nothing_on_storage(void)
{
    uint32_t i, medium, blocks;
    static const uint32_t sizes[4] = { 8, 512, 513, 1536 };

    for (medium = 1; medium < 5; medium += 3)                   /* 4: BL1 itself came by the stream of the ROM
                                                                 * 4이면 BL1 자체가 ROM의 스트림으로 왔다. */
        for (i = 0; i < 4; i++) {
            t_case("storage empty, %u bytes by stream, medium %u", sizes[i], medium);
            file_image(sizes[i], 0);
            blocks = uart_k.len / 512;
            rom_block(medium, medium == 4 ? 0 : 1, medium == 4 ? 4 : 1, 0);
            run();
            started_by_stream(medium);
            CHECK(uart_asked == blocks && uart_out_n == blocks + 1 && run_.rounds == 0, "asked %u times for %u blocks",
                  uart_asked, blocks);
        }
    t_case("storage empty, no valid block of a ROM: every image came by stream");
    file_image(700, 0);
    rom_block(1, 1, 1, 0);
    run_.r1 = 0;
    run();
    run_.r1 = 0x4342574Bu;
    started_by_stream(4);
    t_case("signature block by stream");
    file_image(700, 100);
    rom_block(1, 1, 1, 0);
    run();
    started_by_stream(1);
    CHECK(sig_calls == 1 && (share()->flags & 0x10), "the hook did not see the signature block");
    t_case("state words of a file mean nothing");
    file_image(700, 0);
    set_state(file, 1, 1, 0);
    rom_block(1, 1, 1, 0);
    run();
    CHECK(run_.out == OUT_JUMP && share()->fw_how == 4, "how %u", share()->fw_how);
}

/* A file that is refused: 'E' and the code, then BL1 offers the stream again.
 * 파일이 거부되면 'E'와 코드를 보낸 뒤 BL1이 다시 스트림을 제공한다. */
static void refused(const char *what, uint32_t code, int payload)
{
    char want[3] = { 'E', (char)code, 0 };
    uint32_t i, found = 0;

    t_case("refused: %s", what);
    if (!payload)
        reseal(file);
    rom_block(1, 1, 1, 0);
    run_.max_rounds = 2;
    run();
    run_.max_rounds = 100;
    CHECK(run_.out == OUT_ROUNDS, "BL1 with a stream does not go on");
    for (i = 0; i + 1 < uart_out_n; i++)
        found += uart_out[i] == want[0] && uart_out[i + 1] == want[1];
    CHECK(!medium_cur(), "a rejected stream stayed open");
    CHECK(found == 2, "'E' %02X sent %u times in 2 rounds", code, found);
    CHECK(!memchr(uart_out, 'K', uart_out_n), "'K' for a refused image");
}

static void refusals(void)
{
    file_image(700, 0);
    file[5] = 1;
    refused("type 1 (BL1)", 0x14, 0);
    file_image(700, 0);
    file[0] = 0;
    refused("magic", 0x11, 0);
    file_image(700, 0);
    file[24] ^= 1;
    refused("header CRC", 0x13, 1);
    file_image(700, 0);
    file[0x1000 + 699] ^= 1;
    refused("payload CRC", 0x21, 1);
    file_image(700, 0);
    uart_k.stop_after = 100;
    refused("silent inside the header", 0x10, 1);
    file_image(700, 0);
    uart_k.stop_after = 0x1000 + 600;
    refused("silent inside the payload", 0x20, 1);
    uart_k.stop_after = 0;
}

/* Bytes that nobody asked for (noise, the rest of a broken transfer) are not the start of the answer to the first '?'.
 * 요청하지 않은 바이트(잡음, 끊긴 전송의 잔여 데이터)를 첫 '?'의 응답 시작으로 보면 안 된다. */
static void stale_bytes(void)
{
    uint32_t n;

    for (n = 1; n < 4; n += 2) {
        t_case("%u bytes in the receiver before the first '?'", n);
        file_image(700, 0);
        uart_k.stale = n;
        rom_block(1, 1, 1, 0);
        run();
        started_by_stream(1);
        CHECK(run_.rounds == 0, "only after %u rounds", run_.rounds);
    }
    t_case("a receiver that never runs dry");
    uart_k.stale = FOR_EVER;
    refused("nothing but 0x55", 0x11, 1);
    uart_k.stale = 0;
}

static void timing(void)
{
    t_case("first byte after 1.99 s, a gap of 0.99 s");         /* the bounds are 2 s and 1 s / 시간 한도는 2 s와 1 s다. */
    file_image(8, 0);
    uart_k.first_ms = 1990;
    uart_k.gap_ms = 990;
    rom_block(1, 1, 1, 0);
    run();
    started_by_stream(1);
    CHECK(run_.rounds == 0, "only after %u rounds", run_.rounds);
    uart_k.first_ms = uart_k.gap_ms = 0;
}

/* The flag "recovery": 10 rounds on the stream alone, then storage as well.
 * "recovery" 플래그가 있으면 10회는 스트림만 시도하고 그 뒤에는 저장장치도 확인한다. */
static void passed_on(void)
{
    int first_read;

    t_case("recovery flag, silent sender: storage after 10 rounds");
    memset(&uart_k, 0, sizeof(uart_k));
    put_confirmed_pair(1);
    rom_block(1, 1, 1, 0x02);
    run();
    expect_start(3, 1);
    first_read = ev_find(0, EV_READ, 0, 0, 0xFFFF);
    CHECK(uart_asked == 10 && run_.rounds == 10 && first_read == 0, "%u rounds, asked %u times", run_.rounds, uart_asked);
    CHECK(now_ms() >= 20000, "the stream was offered for %.0f ms only", now_ms());
    CHECK(!(share()->flags & 2), "the flag is still set");
    t_case("recovery flag, image by stream although storage has one");
    file_image(700, 0);
    rom_block(1, 1, 1, 0x02);
    run();
    started_by_stream(1);
    CHECK(!emmc_seen.cmds, "storage was used");
    t_case("no recovery flag: storage first, the stream is not used");
    rom_block(1, 1, 1, 0);
    run();
    expect_start(3, 1);
    CHECK(!uart_out_n, "%u bytes sent", uart_out_n);
}

void t12_stream(void)
{
    uint32_t medium;

    t_opt.stream = 1;
    for (medium = 1; medium < 4; medium += 2) {                 /* what the tests before this one left there
                                                                 * 앞선 테스트가 그곳에 남긴 내용 */
        erase_slot(medium, 3);
        erase_slot(medium, 4);
    }
    nothing_on_storage();
    refusals();
    stale_bytes();
    timing();
    t_case("BL1 on trial, nothing on storage, silent sender");
    memset(&uart_k, 0, sizeof(uart_k));
    rom_block(1, 1, 2, 0);
    run();
    expect_reset(1);
    passed_on();
}
