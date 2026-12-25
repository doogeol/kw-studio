/* doc/kernel/errors.md: what a call answers where it may not wait. */
#include "doc_snip.h"

static kw_sem_t empty;

/* doc:begin codes */
static void codes(void)
{
    static kw_spinlock_t lock;
    uint32_t key;
    int r;

    doc_print("KW_NO_WAIT:       %d\n", kw_sem_take(&empty, KW_NO_WAIT));       /* KW_EAGAIN */
    doc_print("after 5 ms:       %d\n", kw_sem_take(&empty, KW_MS(5)));         /* KW_ETIMEOUT */
    key = kw_spin_lock(&lock);                      /* interrupts are masked: nobody may wait here */
    r = kw_sem_take(&empty, KW_MS(5));
    kw_spin_unlock(&lock, key);
    doc_print("under a spinlock: %d\n", r);                                     /* KW_EISR, and nothing has changed */
}
/* doc:end codes */

void doc_main(void)
{
    kw_sem_init(&empty, 0, 1);
    codes();
}
