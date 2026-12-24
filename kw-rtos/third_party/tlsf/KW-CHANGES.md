# TLSF by Matt Conte, as kw-rtos uses it

Source: https://github.com/mattconte/tlsf, version 3.2, commit in `COMMIT`. BSD licence: the text is at the head of `tlsf.h`.

| File | |
|---|---|
| `tlsf.h`, `README.md` | byte for byte, with the line ends (CR LF) of the source |
| `tlsf.c` | one edit, marked `KW-EDIT 1` |
| `COMMIT`, `KW-CHANGES.md`, `.gitattributes`, `libc/` | ours |

## KW-EDIT 1: the number of lists can be set from outside

`SL_INDEX_COUNT_LOG2` and `FL_INDEX_MAX` of a 32-bit CPU are enum constants, which no macro reaches. They take
`TLSF_SL_INDEX_COUNT_LOG2` and `TLSF_FL_INDEX_MAX` now, with the values of the source, 5 and 30, as defaults. With those the
table takes 3188 bytes; a heap of 128 KB needs 488.

SHA-256 of the untouched `tlsf.c`: `0f614bc9e2f0a6dea6c40bd7a9fa5c5fb5e0212d1d3027e747c36ae1e4171c61`. The edit:

```diff
@@ -211,6 +211,14 @@
 /*
 ** Constants.
 */
+
+/* KW-EDIT 1: both numbers of lists can be set from outside; the defaults are upstream's. */
+#ifndef TLSF_SL_INDEX_COUNT_LOG2
+#define TLSF_SL_INDEX_COUNT_LOG2 5
+#endif
+#ifndef TLSF_FL_INDEX_MAX
+#define TLSF_FL_INDEX_MAX 30
+#endif
 
 /* Public constants: may be modified. */
 enum tlsf_public
@@ -219,7 +227,7 @@
 	** values require more memory in the control structure. Values of
 	** 4 or 5 are typical.
 	*/
-	SL_INDEX_COUNT_LOG2 = 5,
+	SL_INDEX_COUNT_LOG2 = TLSF_SL_INDEX_COUNT_LOG2,	/* KW-EDIT 1: was 5 */
 };
 
 /* Private constants: do not modify. */
@@ -252,7 +260,7 @@
 	*/
 	FL_INDEX_MAX = 32,
 #else
-	FL_INDEX_MAX = 30,
+	FL_INDEX_MAX = TLSF_FL_INDEX_MAX,	/* KW-EDIT 1: was 30 */
 #endif
 	SL_INDEX_COUNT = (1 << SL_INDEX_COUNT_LOG2),
 	FL_INDEX_SHIFT = (SL_INDEX_COUNT_LOG2 + ALIGN_SIZE_LOG2),
```

`tests/tools/test_tlsf_library.py` takes the edit back and compares the sum.

## Everything else is around it

`kernel/kw_heap_tlsf.h` includes `tlsf.c` into itself and says what it does about the alignment to 8 bytes, the largest region,
the search and bad pointers. `libc/` has three empty headers in place of `<assert.h>`, `<stdio.h>` and `<stdlib.h>`; only
`kernel/kw_heap.c` is compiled with them.

## A new version

1. Copy `tlsf.c`, `tlsf.h`, `README.md`; write the commit into `COMMIT` and the new sum above.
2. Apply the edit.
3. Run the tests `heap*`, `ipc_tlsf`, `sched_tlsf`, `regress_tlsf`, `tool.tlsf_library` and, for the 32-bit code, `qemu.kern_heap*`.
