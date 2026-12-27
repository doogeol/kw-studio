/* Assorted algorithms with pointers, indexing and multiplication: base64, matrices, a linked list and a
 * binary tree in static pools, an open-addressing hash table, run-length coding and a sieve.
 * 포인터, 인덱싱, 곱셈을 쓰는 여러 알고리즘이다. base64, 행렬, 정적 풀의 연결 리스트와 이진 트리, 개방 주소법 해시 테이블,
 * 실행 길이 부호화, 체를 다룬다. */
#include "out.h"

static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static NOINLINE size_t base64_encode(const uint8_t *in, size_t n, char *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n)
            v |= (uint32_t)in[i + 1] << 8;
        if (i + 2 < n)
            v |= in[i + 2];
        out[o++] = alphabet[v >> 18];
        out[o++] = alphabet[v >> 12 & 63];
        out[o++] = i + 1 < n ? alphabet[v >> 6 & 63] : '=';
        out[o++] = i + 2 < n ? alphabet[v & 63] : '=';
    }
    out[o] = 0;
    return o;
}

static int value_of(char c)
{
    for (int i = 0; i < 64; i++)
        if (alphabet[i] == c)
            return i;
    return -1;
}

static NOINLINE size_t base64_decode(const char *in, uint8_t *out)
{
    size_t o = 0;
    for (; in[0]; in += 4) {
        uint32_t v = (uint32_t)value_of(in[0]) << 18 | (uint32_t)value_of(in[1]) << 12;
        out[o++] = (uint8_t)(v >> 16);
        if (in[2] != '=') {
            v |= (uint32_t)value_of(in[2]) << 6;
            out[o++] = (uint8_t)(v >> 8);
        }
        if (in[3] != '=')
            out[o++] = (uint8_t)(v | (uint32_t)value_of(in[3]));
    }
    return o;
}

#define DIM 6
static NOINLINE void matmul(int32_t r[DIM][DIM], int32_t a[DIM][DIM], int32_t b[DIM][DIM])
{
    for (int i = 0; i < DIM; i++)
        for (int j = 0; j < DIM; j++) {
            int32_t sum = 0;
            for (int k = 0; k < DIM; k++)
                sum += a[i][k] * b[k][j];
            r[i][j] = sum;
        }
}

struct node {
    struct node *next;
    struct node *left, *right;
    uint32_t key;
};
static struct node pool[64];

static NOINLINE struct node *reverse(struct node *head)
{
    struct node *previous = 0;
    while (head) {
        struct node *next = head->next;
        head->next = previous;
        previous = head;
        head = next;
    }
    return previous;
}

static NOINLINE struct node *insert(struct node *root, struct node *n)
{
    if (!root)
        return n;
    if (n->key < root->key)
        root->left = insert(root->left, n);
    else
        root->right = insert(root->right, n);
    return root;
}

static NOINLINE uint32_t walk(const struct node *root, uint32_t h, int depth)
{
    if (!root)
        return h;
    h = walk(root->left, h, depth + 1);
    h = mix(h, root->key + (uint32_t)depth);
    return walk(root->right, h, depth + 1);
}

#define SLOTS 64
static uint32_t slots[SLOTS], slot_values[SLOTS];

static NOINLINE uint32_t *lookup(uint32_t key)      /* key != 0; linear probing / key != 0이며 선형 탐사를 쓴다. */
{
    uint32_t i = (key * 2654435761u) >> 26;
    while (slots[i] && slots[i] != key)
        i = (i + 1) % SLOTS;
    slots[i] = key;
    return &slot_values[i];
}

static NOINLINE size_t rle(const uint8_t *in, size_t n, uint8_t *out)
{
    size_t o = 0;
    for (size_t i = 0; i < n;) {
        size_t run = 1;
        while (i + run < n && in[i + run] == in[i] && run < 255)
            run++;
        out[o++] = (uint8_t)run;
        out[o++] = in[i];
        i += run;
    }
    return o;
}

static uint8_t sieve[QUICK ? 400 : 3000];

int test_main(void)
{
    uint32_t seed = opaque(0xA1607175), h = 0;
    uint8_t data[50], back[60];
    char text[80];
    for (size_t n = 0; n < sizeof(data); n++)
        data[n] = (uint8_t)rnd(&seed);
    for (size_t n = 0; n <= sizeof(data); n += 7) {
        size_t length = base64_encode(data, n, text);
        size_t decoded = base64_decode(text, back);
        h = mix(h, (uint32_t)length << 8 | (uint32_t)decoded);
        for (size_t i = 0; i < length; i++)
            h = mix(h, (uint8_t)text[i]);
        for (size_t i = 0; i < decoded; i++)
            h = mix(h, back[i] == data[i]);
    }
    out_kv("base64", h);
    base64_encode((const uint8_t *)"Man is distinguished", 20, text);
    out_str(text);
    out_byte('\n');

    static int32_t a[DIM][DIM], b[DIM][DIM], c[DIM][DIM];
    for (int i = 0; i < DIM; i++)
        for (int j = 0; j < DIM; j++) {
            a[i][j] = (int32_t)(rnd(&seed) % 2001) - 1000;
            b[i][j] = i == j ? 3 : (int32_t)(rnd(&seed) % 7) - 3;
        }
    for (int round = 0; round < 3; round++) {
        matmul(c, a, b);
        matmul(a, c, b);
    }
    for (int i = h = 0; i < DIM * DIM; i++)
        h = mix(h, (uint32_t)a[i / DIM][i % DIM]);
    out_kv("matrix", h);

    struct node *head = 0, *root = 0;
    for (int i = 0; i < 64; i++) {
        pool[i].key = rnd(&seed) >> 20;
        pool[i].next = head;
        head = &pool[i];
    }
    head = reverse(head);
    for (h = 0; head; head = head->next) {
        h = mix(h, head->key);
        root = insert(root, head);
    }
    out_kv("list", h);
    out_kv("tree", walk(root, 0, 0));

    for (int i = 0; i < 200; i++) {
        uint32_t key = rnd(&seed) % 40 + 1;
        *lookup(key) += key * (uint32_t)i;
    }
    for (int i = h = 0; i < SLOTS; i++)
        h = mix(mix(h, slots[i]), slot_values[i]);
    out_kv("hash table", h);

    uint8_t runs[64], packed[130];
    for (unsigned i = 0; i < sizeof(runs); i++)
        runs[i] = (uint8_t)(rnd(&seed) % 100 < 70 && i ? runs[i - 1] : rnd(&seed) % 4);
    size_t packed_size = rle(runs, sizeof(runs), packed);
    for (size_t i = h = 0; i < packed_size; i++)
        h = mix(h, packed[i]);
    out_kv("rle", h << 8 | (uint32_t)packed_size);

    uint32_t primes = 0, last = 0;
    for (unsigned i = 2; i < sizeof(sieve); i++)
        if (!sieve[i]) {
            primes++;
            last = i;
            for (unsigned j = i * i; j < sizeof(sieve); j += i)
                sieve[j] = 1;
        }
    out_kv("primes", primes << 16 | last);
    return 0;
}
