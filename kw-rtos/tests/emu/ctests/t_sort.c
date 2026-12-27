/* Sorting: insertion sort, recursive quicksort, heap sort and a stable insertion sort of structures,
 * each checked for order and summarised by a position-dependent checksum.
 * 삽입 정렬, 재귀 퀵 정렬, 힙 정렬, 구조체의 안정 삽입 정렬이다. 각각 순서를 확인하고 위치에 따라 달라지는 체크섬으로
 * 요약한다. */
#include "out.h"

#define MAXN (QUICK ? 200 : 1200)

struct record {
    uint16_t key;
    uint8_t tag;
    uint32_t serial;
};

static int32_t a32[MAXN];
static uint32_t u32[MAXN];
static uint16_t u16[MAXN];
static struct record records[MAXN];

static NOINLINE void insertion_sort(int32_t *v, int n)
{
    for (int i = 1; i < n; i++) {
        int32_t x = v[i];
        int j = i - 1;
        for (; j >= 0 && v[j] > x; j--)
            v[j + 1] = v[j];
        v[j + 1] = x;
    }
}

static NOINLINE void quicksort(uint32_t *v, int lo, int hi)
{
    while (lo < hi) {
        uint32_t pivot = v[lo + (hi - lo) / 2];
        int i = lo, j = hi;
        while (i <= j) {
            while (v[i] < pivot)
                i++;
            while (v[j] > pivot)
                j--;
            if (i <= j) {
                uint32_t t = v[i];
                v[i++] = v[j];
                v[j--] = t;
            }
        }
        if (j - lo < hi - i) {              /* recurse into the smaller part / 더 작은 부분에 재귀 호출한다. */
            quicksort(v, lo, j);
            lo = i;
        } else {
            quicksort(v, i, hi);
            hi = j;
        }
    }
}

static void sift_down(uint16_t *v, int root, int n)
{
    for (;;) {
        int child = 2 * root + 1;
        if (child >= n)
            return;
        if (child + 1 < n && v[child + 1] > v[child])
            child++;
        if (v[root] >= v[child])
            return;
        uint16_t t = v[root];
        v[root] = v[child];
        v[child] = t;
        root = child;
    }
}

static NOINLINE void heap_sort(uint16_t *v, int n)
{
    for (int i = n / 2 - 1; i >= 0; i--)
        sift_down(v, i, n);
    for (int i = n - 1; i > 0; i--) {
        uint16_t t = v[0];
        v[0] = v[i];
        v[i] = t;
        sift_down(v, 0, i);
    }
}

static NOINLINE void sort_records(struct record *v, int n)     /* stable: equal keys keep their order
                                                                * 안정 정렬이므로 키가 같으면 기존 순서를 유지한다. */
{
    for (int i = 1; i < n; i++) {
        struct record x = v[i];
        int j = i - 1;
        for (; j >= 0 && v[j].key > x.key; j--)
            v[j + 1] = v[j];
        v[j + 1] = x;
    }
}

static NOINLINE int find(const uint32_t *v, int n, uint32_t x)     /* binary search: index or -1
     * 이진 탐색은 인덱스 또는 -1을 반환한다. */
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = lo + (hi - lo) / 2;
        if (v[mid] == x)
            return mid;
        if (v[mid] < x)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return -1;
}

static int run(int n, uint32_t seed)
{
    uint32_t h = 0;
    int bad = 0;
    for (int i = 0; i < n; i++) {
        uint32_t r = rnd(&seed);
        a32[i] = (int32_t)r;
        u32[i] = r >> (r & 15);
        u16[i] = (uint16_t)(r >> 9);
        records[i].key = (uint16_t)(r % 13);
        records[i].tag = (uint8_t)(r >> 24);
        records[i].serial = (uint32_t)i;
    }
    insertion_sort(a32, n);
    quicksort(u32, 0, n - 1);
    heap_sort(u16, n);
    sort_records(records, n);
    for (int i = 0; i < n; i++) {
        h = mix(h, (uint32_t)a32[i]);
        h = mix(h, u32[i]);
        h = mix(h, u16[i]);
        h = mix(h, (uint32_t)records[i].key << 8 | records[i].tag);
        h = mix(h, records[i].serial);
        if (i && (a32[i - 1] > a32[i] || u32[i - 1] > u32[i] || u16[i - 1] > u16[i] ||
                  records[i - 1].key > records[i].key ||
                  (records[i - 1].key == records[i].key && records[i - 1].serial > records[i].serial)))
            bad++;
    }
    if (n) {
        h = mix(h, (uint32_t)find(u32, n, u32[n / 3]) == (uint32_t)-1);
        h = mix(h, (uint32_t)find(u32, n, 0xFFFFFFFE));
    }
    out_str("n=");
    out_dec(n);
    out_str(" bad=");
    out_dec(bad);
    out_str(" sum=");
    out_hex(h);
    out_byte('\n');
    return bad;
}

int test_main(void)
{
    static const int sizes[] = { 0, 1, 2, 3, 10, 64, 100, MAXN };
    int bad = 0;
    for (unsigned i = 0; i < sizeof(sizes) / sizeof(sizes[0]); i++)
        bad += run(sizes[i], opaque(0x1234567 + i));
    return bad != 0;
}
