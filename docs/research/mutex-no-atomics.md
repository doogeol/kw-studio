# Mutual exclusion between CPU cores without atomic read-modify-write instructions (kw-rtos)

Phase "Research", topic `mutex-no-atomics`. Written 2026-12-23.
Reader: engineers/agents who will design and implement the kw-rtos atomic layer and lock backends
(`SWLOCK`, `SYNCLOCK`) without redoing this work.

## 0. How to read these notes

| Tag | Meaning |
|---|---|
| **[V Sx]** | Read in a fetched source during this session. `Sx` = source key of section 1. PDFs were read as extracted text; scanned PDFs through OCR (marked "OCR" in section 1: character-level errors are possible, the structure was cross-checked against a second source where one exists). |
| **[V* Sx]** | Read through a summarising fetch tool, or in a secondary source (course slides, Wikipedia, a later paper that restates the original). Lower fidelity than [V]. |
| **[M]** | From memory, not confirmed in a source this session. Treat as unverified. |
| **[R]** | Read in the kw-rtos repository (branch `feature/kw-rtos-restructure`, baseline `b9f68d3`) this session. |
| **[P]** | Measured this session with a scratch prototype (model checker in Python 3.12, C compiled with arm-none-eabi-gcc 13.3.1 or Apple clang 21 on an arm64 host). Scripts and raw outputs are kept in `research/mutex-no-atomics-probe/` (section 1.4). Nothing was added to the repository itself. |
| **[D]** | Design proposal or derivation by the author of these notes. Not a fact from a source and not a decision of the project owner. |

All pseudo-code is written in my own uniform notation (cores are numbered `0..N-1`, lower number = higher
priority). No GPL source text is reproduced. Where a number is derived from two tagged facts the tags are
combined, e.g. [V A2 + P].

Vocabulary used everywhere below [V S1 section 2, S9 section 1, S12 section 1]:

| Term | Meaning |
|---|---|
| ME | Mutual exclusion: never two cores in the critical section (CS). Safety. |
| DF | Deadlock freedom (= livelock freedom, "progress"): if some core is trying, some core eventually enters. |
| SF | Starvation freedom (= lockout freedom): every trying core eventually enters. |
| BB(f) | Bounded bypass: after a core has completed the first instruction of `lock`, others enter at most `f(N)` times before it does (definition 3.1 of S12). "Post-doorway" BB counts only after a bounded prefix (the doorway). |
| FCFS | A core that finished its doorway before another started its doorway enters first. |
| atomic register | Reads and writes of one variable behave as if totally ordered (Dijkstra's 1965 assumption: simultaneous accesses to one location happen one after the other in an unknown order [V S4]). |
| SWMR / MWMR | single-writer / multi-writer, multi-reader variable. A per-core flag is SWMR; a `turn` word is MWMR. |

## 1. Sources actually fetched

### 1.1 Papers, books (as far as reachable), course material

| Key | Document | URL fetched | How read | Used for |
|---|---|---|---|---|
| S1 | L. Lamport, "The Mutual Exclusion Problem: Part II - Statement and Solutions", J. ACM 33(2):327-348, 1986 (author's version, revision of June 26, 2000, 37 pages) | https://lamport.azurewebsites.net/pubs/mutual2.pdf | text | flag protocol (sec. 3.1, Theorem 2), One-Bit Algorithm (Fig. 1, Theorem 3), Three-Bit Algorithm (Fig. 2, Theorem 5), N-Bit FCFS (Fig. 3, Theorem 7), property definitions (sec. 2) |
| S2 | L. Lamport, "A Fast Mutual Exclusion Algorithm", ACM TOCS 5(1):1-11, 1987 (SRC report version) | https://lamport.azurewebsites.net/pubs/fast-mutex.pdf | text | Fischer's timing-based algorithm, Algorithm 1, Algorithm 2, "five writes and two reads", remarks on interrupts and static-priority memory access |
| S3 | L. Lamport, "A New Solution of Dijkstra's Concurrent Programming Problem", CACM 17(8):453-455, 1974 | https://lamport.azurewebsites.net/pubs/bakery.pdf | OCR | bakery algorithm, no atomicity needed, unbounded numbers |
| S4 | E. W. Dijkstra, "Solution of a Problem in Concurrent Programming Control", CACM 8(9):569, 1965 | https://rust-class.org/static/classes/class19/dijkstra.pdf (course copy of the CACM page) | OCR | problem statement (requirements a-d), the algorithm with `b`, `c`, `k`, "After you"-"After you" blocking |
| S5 | E. W. Dijkstra, EWD123 "Cooperating sequential processes" (1965), transcription | https://www.cs.utexas.edu/~EWD/transcriptions/EWD01xx/EWD123.html | summarising fetch | rejection of the "set flag, test, reset flag, try again" attempt; Dekker's solution; indivisibility assumption |
| S6 | G. L. Peterson, "Myths about the mutual exclusion problem", Information Processing Letters 12(3):115-116, 1981 | https://zoo.cs.yale.edu/classes/cs323/doc/Peterson.pdf (course copy) | OCR | two-process algorithm (Fig. 1), the two "primitive" halves (Fig. 2), n-process generalisation (Fig. 3) |
| S7 | J. E. Burns, N. A. Lynch, "Mutual exclusion using indivisible reads and writes", Proc. 18th Allerton Conf., pp. 833-842, 1980 | https://groups.csail.mit.edu/tds/papers/Lynch/allertonconf.pdf | OCR | the N-binary-variable algorithm (Theorem 1), lower-bound lemmas |
| S8 | N. Lynch, MIT 6.852 Distributed Algorithms, Fall 2009, Class 14 slides | https://ocw.mit.edu/courses/6-852j-distributed-algorithms-fall-2009/8a44b467137cd60829a7043934fca8d0_MIT6_852JF09_lec14.pdf | text | Burns' algorithm code and proof sketch, lower bound of n registers |
| S9 | J. H. Anderson, Y.-J. Kim, T. Herman, "Shared-memory mutual exclusion: major research trends since 1986" (authors' revision of January 2003; the journal reference, Distributed Computing 16, 2003, is [M]) | https://www.cs.unc.edu/~anderson/papers/survey.pdf | text | history, Theorem 18 (Burns-Lynch), timing-based algorithms (Fischer), fast mutual exclusion |
| S10 | B. K. Szymanski, "A simple solution to Lamport's concurrent programming problem with linear wait", Proc. ICS '88, pp. 621-626 | https://rp2015.mimuw.edu.pl/teaching/13_14/PWiR/zadanie1/szymanski.88.pdf (course copy) | OCR | flag algorithm (values 0..4), claimed properties |
| S11 | R. van Glabbeek, B. Luttik, M. Spronck, "Just Verification of Mutual Exclusion Algorithms", arXiv:2507.13198v1 (CONCUR 2025) | https://arxiv.org/pdf/2507.13198 | text | model-checked table (mCRL2, N = 2 or 3) for Dijkstra, Knuth, Peterson, Burns-Lynch, Lamport 1-bit / 3-bit, Szymanski variants, "DFtoSF"; normalised pseudo-code of Knuth 1966; broken Szymanski variants |
| S12 | R. van Glabbeek, D. Gorla, M. Spronck, "On the Notions of Bounded Bypass, and How to Make any Deadlock-Free MUTEX Protocol Satisfy One of Them", arXiv:2606.19003v1 (Distributed Computing 39, 2026) | https://arxiv.org/pdf/2606.19003 | text | definition of bounded bypass, Bar-David's 1998 algorithm (Algorithm 3), bound n(n-1)-1 (Theorem 4.6), model checking of it around Lamport's one-bit lock |
| S13 | H. Attiya, R. Guerraoui, D. Hendler, P. Kuznetsov, M. Michael, M. Vechev, "Laws of Order: Expensive Synchronization in Concurrent Algorithms Cannot be Eliminated", POPL 2011 | https://www.cs.bgu.ac.il/~hendlerd/papers/p168-expensiveSynch.pdf | text (pages 1-4) | RAW / AWAR impossibility result |
| S14 | Lecture "Mutual Exclusion" based on the companion slides of Herlihy & Shavit, *The Art of Multiprocessor Programming* (modified by T. Wies, NYU) | https://cs.nyu.edu/wies/teaching/ppc-14/material/lecture02.pdf | text | LockOne, LockTwo, Peterson, Filter, Bakery, bounded waiting, lower bound on registers (book content as presented in the slides) |
| S15 | Wikipedia, "Eisenberg & McGuire algorithm" | https://en.wikipedia.org/wiki/Eisenberg_%26_McGuire_algorithm | summarising fetch | pseudo-code of the 1972 algorithm (secondary; the CACM letter itself could not be fetched) |
| S16 | Wikipedia, "Szymański's algorithm" | https://en.wikipedia.org/wiki/Szyma%C5%84ski%27s_algorithm | summarising fetch | cross-check of S10 |
| S17 | Student slides on Taubenfeld's Black-White Bakery (Unicamp MO806, 2007) | https://ic.unicamp.br/~islene/2s2007-mo806/projetos/bw-bakery/Black_white_Bakery.pdf | text | pseudo-code of the black-white bakery (secondary; the DISC 2004 paper could not be fetched) |

### 1.2 Arm, RISC-V and vendor documents

| Key | Document | URL fetched | How read | Used for |
|---|---|---|---|---|
| A1 | Arm Application Note 321, "ARM Cortex-M Programming Guide to Memory Barrier Instructions", ARM DAI 0321A (17 Sep 2012) | https://documentation-service.arm.com/static/5efefb97dbdee951c1cd5aaf | text | DMB/DSB/ISB, Table 3 ordering, Cortex-M0/M0+/M3/M4 implementation notes, sec. 4.3 bit band, 4.18 multi-master, 4.19 semaphores |
| A2 | Cortex-M0 Technical Reference Manual, r0p0, ARM DDI 0432C | https://documentation-service.arm.com/static/5e8e294afd977155116a6a5b | text | sec. 3.3 instruction set, Table 3-1 cycle counts |
| A3 | ARMv7-M Architecture Reference Manual, ARM DDI 0403E.b (ID120114) | https://www.pjrc.com/tmp/ARM_Arch_v7m_reference.pdf (mirror of the Arm document) | text (pages 1-140, 200-320) | A3.4 exclusive monitors, A3.5.3 atomicity, A3.7.2 Figure A3-8, A3.7.3 barriers, A7.7.32 DMB encoding |
| A4 | Cortex-M7 Processor Technical Reference Manual, r1p1, ARM DDI 0489D | https://documentation-service.arm.com/static/5e906da3c8052b1608760e3d | text | 1.2.8 store buffer, 2.5 exclusive monitor, 5.3 memory types, AXI write merging and ordering, non-cacheable reads |
| A5 | AMBA AHB Protocol Specification, ARM IHI 0033C (15 Sep 2021) | https://documentation-service.arm.com/static/6141bf0d674a052ae36ca811 | text | 1.1.3 interconnect, 3.3 locked transfers, 3.4 HSIZE, 3.5 write strobes, 6.1/6.2 byte lanes (Table 6-1), chapter 10 exclusive transfers |
| R1 | RISC-V ISA manual, unprivileged, AsciiDoc sources on branch `main` on 2026-12-23: `src/unpriv/rv32.adoc`, `rvwmo.adoc`, `ztso.adoc`, `a-st-ext.adoc`, `zalrsc.adoc`, `mm-explanatory.adoc` | https://raw.githubusercontent.com/riscv/riscv-isa-manual/main/src/unpriv/<file> | summarising fetch | FENCE semantics, RVWMO preserved-program-order rules, Ztso, A = Zalrsc + Zaamo, mapping tables |
| R2 | riscv-opcodes, `extensions/rv_i` (branch `master`) | https://raw.githubusercontent.com/riscv/riscv-opcodes/master/extensions/rv_i | summarising fetch | FENCE and FENCE.TSO encodings |
| H1 | RP2040 Datasheet, Raspberry Pi Ltd, release 14 (build date 17/12/2026) | https://pip-assets.raspberrypi.com/categories/814-rp2040/documents/RP-008371-DS-3-rp2040-datasheet.pdf (reached through redirects from datasheets.raspberrypi.com) | text (pages 1-80) | sec. 2.3.1.3 hardware spinlocks, SIO register list |
| H2 | pico-sdk, `src/rp2_common/pico_atomic/atomic.c` (BSD-3-Clause) | https://raw.githubusercontent.com/raspberrypi/pico-sdk/master/src/rp2_common/pico_atomic/atomic.c | summarising fetch | prior art: `__atomic_*` library calls implemented under one hardware spin lock |
| H3 | Linux kernel documentation, "Hardware Spinlock Framework" | https://docs.kernel.org/locking/hwspinlock.html | summarising fetch | concept and interface shape of hardware lock drivers (described in my own words) |
| H4 | Spinlock header of a third-party open-source RTOS (Apache-2.0) | name and address taken out on 2026-12-25 by order of the owner; a fact that rests on this key alone cannot be checked again from this note | summarising fetch | how an SMP spinlock is built when atomics exist |

### 1.3 Fetch attempts that failed; sources NOT read this session

| Wanted | Result |
|---|---|
| ACM Digital Library PDFs (Eisenberg-McGuire 1972, Knuth 1966, Szymanski 1988) | HTTP 403. E-M is covered only by S15, Knuth only by the normalised listing in S11, Szymanski by the course copy S10. |
| Burns & Lynch, "Bounds on shared memory for mutual exclusion", Information and Computation 107(2):171-184, 1993 | Not fetched. The 1980 conference version S7 was read; the 1993 citation is taken from S8, S9, S11, S12. |
| Taubenfeld, "The Black-White Bakery Algorithm...", DISC 2004 (LNCS 3274, pp. 56-70) | Publisher page only (paywall). Pseudo-code from S17 (secondary). |
| Herlihy & Shavit, *The Art of Multiprocessor Programming* (book text) | O'Reilly page HTTP 403. Content taken from S14; section numbers are [M]. |
| Raynal, *Concurrent Programming: Algorithms, Principles, and Foundations* (Springer 2013) | Springer redirected to a login page (not followed). Cited only through S11/S12 (they cite its sec. 2.2.2 and pp. 9-11). |
| Taubenfeld, *Synchronization Algorithms and Concurrent Programming* (2006) | Not fetched; cited through S12 (exercise 2.34). |
| ARMv6-M Architecture Reference Manual (DDI 0419), Cortex-M0+ TRM, Cortex-M3 TRM | Not fetched. ARMv6-M facts come from A1, A2 and the "ARMv6-M, ARMv7-M" encoding line of A3. |
| STM32 HSEM description (wiki.st.com), EPFL record of S13, a Dijkstra copy at di.ens.fr | timeout / HTTP 405 / 404. |
| de Bruijn 1967, Peterson & Fischer 1977, Kessels 1982, Alagarsamy 2003 | Not searched for; mentioned as [M] only. |

### 1.4 Experiments run this session [P]

Folder `research/mutex-no-atomics-probe/`:

| Path | What it is |
|---|---|
| `mc/mutex_mc.py` | Explicit-state model checker (pure standard library). 18 algorithm encodings, interleaving exploration, ME / DF / SF / bounded-bypass checks (Tarjan SCC with process fairness), lockstep ("one step per core per tick") exploration, deterministic lockstep runs. |
| `mc/run1.py`, `run2.py`, `run4.py` + `out_async.txt`, `out_fcfs.txt`, `out_multiword.txt` | Asynchronous checks for N = 2, 3, 4 (some up to 6). |
| `mc/run_lockstep.py`, `run_det.py`, `run_think.py` + `out_lockstep.txt`, `out_det.txt`, `out_think.txt` | Lockstep checks. |
| `cc/builtins.c` | What GCC emits for `__atomic_*` on Cortex-M0/M0+/M3/M4/M7. |
| `cc/swlock.c` | Size prototype: four guard variants + emulated atomics (Cortex-M0, Cortex-M3). |
| `host/hostlock.c` | The flag lock on real host threads, with and without the fence. |
| `tools/pdftext.swift` | Helper used to turn fetched PDFs into text (PDFKit, Vision OCR for scans). |

The checker was validated against published results before its output was trusted: Bar-David's wrapper around
the one-bit lock gives a tight bypass bound of exactly n(n-1)-1 = 1, 5 for n = 2, 3 in S12 (their mCRL2 runs);
my checker returns 1, 5 and also 11 for n = 4. Knuth 1966 gives 1, 3, 7 (= 2^(N-1) - 1), Eisenberg-McGuire
gives 1, 2, 3 (= N - 1), the filter lock is starvation-free with unbounded bypass, Dijkstra 1965 and Lamport's
fast mutex are DF but not SF: all as the literature states [V S9, S11, S14].

## 2. Findings

### 2.1 What theory fixes before any design choice

1. **N shared variables are necessary.** Any deadlock-free N-process mutual exclusion algorithm that uses
   only reads and writes needs at least N shared variables, whatever their size and even if every core may
   write every variable [V S7 lower bound; S8 slides 22-23; S9 Theorem 18; S14]. N one-bit flags are also
   sufficient [V S7 Theorem 1; S1 sec. 3.2]. "One flag per core" is therefore the minimum, not a design
   weakness. (Only a timing assumption gets below N: Fischer's algorithm uses one word, see 2.5.)
2. **Either a read-after-write pattern or an atomic read-modify-write is unavoidable.** Every mutual
   exclusion implementation must contain, on the solo path, either RAW (a write to shared A followed by a read
   of a different shared B) or AWAR (an atomic read-then-write). RAW needs a memory fence on every processor
   that buffers stores, including TSO machines [V S13 abstract, sec. 1, footnote 1]. Without atomic
   instructions (our premise) the lock *must* be "store my variable, then load someone else's", and that
   store-to-load order must be enforced (section 2.7).
3. **The flag protocol.** All of Lamport's 1986 solutions rest on one rule: to enter, a process first sets its
   own flag and then finds every other flag clear; this alone gives mutual exclusion [V S1 sec. 3.1,
   Theorem 2]. Dijkstra's 1965 proof [V S4], Burns-Lynch [V S7, S8] and the "LockOne" proof in the
   Herlihy-Shavit material [V S14] are the same argument.
4. **Informal proofs in this field are unreliable** (Lamport's own warning, repeated in S11/S12) [V S1
   conclusion; S11; S12]. S11 found published algorithms that violate mutual exclusion (2.5). Consequence for
   kw-rtos: every variant that is shipped must be model-checked; the checker exists (1.4).

### 2.2 Safety lemma (flag principle) and what it needs from the memory system

Shared: `F[0..N-1]`, `F[i]` written only by core `i`, initially 0. Assume sequentially consistent accesses
(one global order that respects every core's program order).

**Lemma 1.** Suppose every core `i` enters the CS only through this pattern: `W_i`: `F[i] := 1`; then, for
every `k != i`, a read `R_ik` of `F[k]` that returns 0; then the CS; then `X_i`: `F[i] := 0`; with no write to
`F[i]` between `W_i` and `X_i`. Then no two cores are in the CS at the same time.

*Proof* [D, same argument as V S1 Theorem 2 / S7 / S14]. Let `i`, `k` both be in the CS at time T. `F[k] = 1`
during `[W_k, X_k)` and `R_ik` returned 0, so `R_ik` is outside that interval; as `R_ik < T < X_k`, we get
`R_ik < W_k`. Symmetrically `R_ki < W_i`. With `W_i < R_ik` and `W_k < R_ki`:
`W_i < R_ik < W_k < R_ki < W_i`, a contradiction. QED.

**Corollary 1 (policy independence) [D].** Lemma 1 says nothing about what a core does when it sees another
flag set. Who retreats, how long it waits, turn words, delays, priorities: none of it can break mutual
exclusion, as long as the acquiring path is "last set of my flag, then every other flag read as 0, then enter".
Confirmed by enumeration: ME holds for every variant in the probe (symmetric, asymmetric, with and without
waits, with delays, wrapped) for N = 2..4 [P].

**What the proof uses** [D]:

| Used fact | Meaning for hardware/software |
|---|---|
| `W_i` precedes `R_ik` in the global order | my flag store must be visible to every other core before my loads of their flags are performed: **store-to-load ordering**, the one ordering store buffers break |
| `F[i]` stays 1 until the CS is over | the release store must not become visible before the CS's own accesses are complete (store-store / load-store order at unlock) |
| CS accesses come after `R_ik` | the loads/stores of the protected data must not be performed before the flag loads (load-load / load-store order after acquisition) |
| each `F[k]` read returns 0 or 1 as last written | single-copy atomic byte/word accesses; no torn or merged-with-neighbour updates (2.7.4) |
| only core `i` writes `F[i]` | flags indexed by *core*, never by thread; an interrupt handler on the same core must not run the protocol concurrently (2.8) |

### 2.3 The owner's protocol, analysed

Owner's description: (1) set my flag, (2) check whether another core set its flag, (3) alone: acquired,
(4) two or more: give my flag up myself, try again, count the lock as acquired only after re-checking.

```
lock(i):                      /* "LITERAL" / symmetric form */
  loop:
    F[i] := 1                 /* (1) */
    mb()
    for k != i: if F[k] != 0 goto retreat      /* (2) */
    return                    /* (3) alone: acquired */
  retreat:
    F[i] := 0                 /* (4) give up myself */
    goto loop                 /*     take again, re-check */
unlock(i): F[i] := 0
```

**Safe.** The acquiring path is exactly the pattern of Lemma 1, so ME holds for any N [D; P: ME true for
N = 2, 3, 4, all interleavings].

**Not deadlock-free.** Schedule `W_0 W_1 R_0 R_1 C_0 C_1` repeated forever (W = set, R = read, C = clear):
each core always sees the other's flag. This is the classic "After you"-"After you" blocking that Dijkstra's
requirement (d) excludes [V S4], and the attempt Dijkstra rejects in EWD123 because it only works when the
speeds happen to differ, while the parties "might very well be identical" [V* S5]. The checker finds the fair
cycle for N = 2, 3, 4 [P].

**In lockstep the livelock is the normal case, not a corner case** [P]. Abstract lockstep model: one tick =
every core performs one shared access; inside a tick the accesses are applied in an arbitration order.

- Two cores that start in the same tick: tick 1 both store 1, tick 2 both read 1, tick 3 both store 0,
  tick 4 = tick 1. Period 3 ticks, forever, for either arbitration order.
- Saturated runs (every core re-requests at once), start offsets 0..4 per core, fixed arbitration order
  ascending or descending: N = 2: 6 of 9 offset combinations never acquire; N = 3: 61 of 61; N = 4: 369 of 369.
- A lockstep livelock cycle exists for every fixed arbitration order (2/2, 6/6, 24/24 permutations for
  N = 2, 3, 4).
- On real host threads the same code does **not** hang: timing jitter breaks the symmetry. Measured on an
  18-CPU arm64 host: N = 4, 200 000 acquisitions per thread finished in 0.36 s with 9.8 million retreats
  (about 12 per acquisition, up to 6534 in a row). So a host-thread test cannot be expected to show this
  defect (2.12).

**Why: three possible sources of asymmetry, the literal protocol has none** [D]. In a deterministic lockstep
system identical cores stay in identical states unless something distinguishes them:

| Source of asymmetry | Used by |
|---|---|
| core index compared inside the algorithm (static priority) | one-bit algorithm, bakery tie-break, Szymanski, the hardware tie-break of RP2040 ("core 0 succeeds" [V H1]) |
| arbitration order of writes to one multi-writer word ("last writer loses/wins") | Dekker/Peterson `turn`, Dijkstra's `k`, Eisenberg-McGuire `turn`, Lamport's `x`, `y` |
| time (different delays) | Fischer, back-off schemes |

Dijkstra's requirement (a) forbade static priority [V S4]; that is why the 1965 solution needs the shared
word `k`. Burns-Lynch drop requirement (a) and get the N-bit optimum.

### 2.4 The one-bit algorithm (Burns-Lynch 1980, Lamport 1986): the asymmetric fix

Found independently by Burns and by Lamport [V S1 sec. 3.2; S9]. Exactly N one-bit SWMR flags.

**Lamport's form** [V S1 Figure 1, restated]:

```
lock(i):
 L: F[i] := 1
    for j := 0 .. i-1:                /* lower-numbered cores have priority */
        if F[j] != 0:
            F[i] := 0                 /* retreat */
            while F[j] != 0: skip     /* wait for that core */
            goto L                    /* take again and re-check everything */
    for j := i+1 .. N-1:
        while F[j] != 0: skip         /* higher-numbered contenders will retreat */
    /* critical section */
unlock(i): F[i] := 0
```

**Burns-Lynch form** [V S7 program text; S8 slide 16, restated]:

```
lock(i):
 L: F[i] := 0
    for j := 0 .. i-1: if F[j] = 1 goto L
    F[i] := 1
    for j := 0 .. i-1: if F[j] = 1 goto L
 M: for j := i+1 .. N-1: if F[j] = 1 goto M
    /* critical section */
unlock(i): F[i] := 0
```

This is the owner's protocol with one change in step (4): **a core gives its flag up only when a
lower-numbered core also has its flag up; the lowest-numbered contender keeps its flag and re-checks until it is
alone.** Every other step ("set, check, alone = acquired, retreat, take again, re-check") is unchanged.

| Property | Result | Source |
|---|---|---|
| ME | yes | Lemma 1; [V S1 Theorem 3; S7 Theorem 1]; [P] N = 2..4 (word forms), N = 2..6 (byte-lane forms) |
| DF | yes, for every schedule, hence also for every lockstep schedule | [V S1 Theorem 3; S7; S8 slides 19-20]; [P] asynchronous model N = 2..4 (word forms), N = 2..6 (byte-lane forms); lockstep with adversarial arbitration order N = 2..4: no livelock cycle |
| SF | no: only core 0 can never starve. Lower-numbered cores can lock a higher-numbered core out for ever | [V S1 sec. 3.4 first paragraph; S8 slide 15]; [P] |
| space | N bits, optimal (2.1) | [V S7] |
| failure behaviour | stays correct if a process stops in its non-critical section with its flag cleared ("shutdown safe", "fail safe") | [V S1 Theorem 3] |
| non-atomic flag reads | ME and DF also hold when a read that overlaps a write may return either value (safe / regular one-bit registers) | [V S1 Theorem 3 is stated for such variables; S11 Table 1: "Burns-Lynch" and "Lamport 1-bit" keep ME + DF in the safe and regular models] |

*Proof idea for DF* (own words, after S1/S7/S8): assume some cores try for ever and nobody enters. The lowest
such core `m` eventually sees all lower flags 0 and never retreats again, so `F[m]` stays 1. Every other trying
core `k > m` scans upward from 0, finds `F[m] = 1` first (everything below `m` is 0), clears its flag and
parks in "wait while `F[m]`". So all flags except `F[m]` become 0 and `m`'s second loop ends: contradiction.

**The wait after the retreat is load-bearing** [P]. If a core retreats and retries at once (no
`while F[j]` and no "check before set"), ME still holds but DF is lost: the higher core's flag pulses for
ever and an unlucky lower core samples it only while it is up. The checker reports a fair livelock cycle for
N = 2, 3, 4 and a lockstep livelock under adversarial arbitration order. Both published forms contain the
wait (Lamport: `while F[j]`; Burns-Lynch: the first loop at `L` runs with the flag down).

**Cost without contention** (shared accesses, lock + unlock) [P, counted by the model]:
Lamport form `N + 1` (1 store, N-1 loads, 1 store); Burns-Lynch form `N + 2 + i` for core `i`.
The Lamport form is the cheaper one and is the one to implement.

**Byte-lane ("snapshot") form** [D, verified P]. If the flags are bytes packed four to a 32-bit word, one
word load returns four flags at once (2.7.4 explains why a byte store does not disturb the neighbours):

```
lock(i):                                   /* N <= 4: one word */
 A: F.byte[i] := 1 ; mb()
 B: s := F.word
    if s & LOWER(i)  goto C                /* a lower-numbered flag is up: retreat */
    if s & OTHERS(i) goto B                /* only higher ones: they retreat, look again */
    return                                 /* alone */
 C: F.byte[i] := 0
 D: if F.word & LOWER(i) goto D
    goto A
```

For more than four cores the flags occupy `W = ceil(N/4)` words and the single load becomes a scan:

```
scan(i):                                   /* returns LOWER, HIGHER or NONE */
    hi := false
    for w := 0 .. W-1:                     /* ascending: words holding lower-numbered cores first */
        s := F.word[w]
        if s & LOWER_IN_WORD(i, w)  return LOWER
        if s & HIGHER_IN_WORD(i, w) hi := true
    return hi ? HIGHER : NONE
lock(i):
 A: F.byte[i] := 1 ; mb()
 B: r := scan(i) ; if r = LOWER goto C ; if r = HIGHER goto B ; return
 C: F.byte[i] := 0
 D: for w := 0 .. i/4: if F.word[w] & LOWER_IN_WORD(i, w) goto D     /* restart the wait */
    goto A
```

Uncontended cost: 1 byte store + 1 word load + 1 byte store = **3 accesses for N <= 4**, `2 + ceil(N/4)` in
general. Model-checked: one word N = 2..4; the multi-word scan with (N, lanes per word) = (3,2), (4,2), (4,1),
(5,2), (5,4), (6,4), (6,2): ME yes, DF yes, SF only core 0, no lockstep livelock [P `out_async.txt`,
`out_multiword.txt`]. Only bit 0 of each byte is used by the plain lock; the masks are
`LOWER(i) = (1 << 8*i) - 1` and `OTHERS(i) = ~(0xFF << 8*i)` on a little-endian word.

**How bad is the unfairness in lockstep?** [P, abstract model, `out_det.txt`, `out_think.txt`]
Saturated deterministic lockstep (each core requests again `think` ticks after its unlock; all start-offset
combinations 0..3; both fixed arbitration orders):

| N | think = 0 | think where nobody starves any more |
|---|---|---|
| 2 | core 1 starves in 5 of 7 runs | think >= 2 |
| 3 | cores 1, 2 starve in 37 of 37 runs (Lamport form) | think >= 8 (Lamport and Burns forms), >= 7 (byte-lane form) |
| 4 | cores 1-3 starve in 175 of 175 runs | not reached up to think = 12: core 3 still starves in 64..174 of 175 runs (Lamport form) |

One tick is one bus access, i.e. roughly 3 to 6 CPU cycles of real code [D, estimate]; the real gap between
an unlock and the next lock of the same core is tens of cycles (return, call, interrupt mask), i.e. about
5 to 10 ticks. Reading: for 2 cores resonance starvation is implausible; for 3 or more cores **sustained**
contention can starve the highest-numbered cores for as long as it lasts. Finite bursts end and the starved core
then proceeds; unbounded starvation needs an unbounded stream of acquisitions by lower-numbered cores. This must
be re-measured on real instruction timing (2.12 c).

### 2.5 Survey: which classic algorithms work for N >= 3 with single-word reads and writes

All algorithms below need only atomic word (or byte) loads and stores. "Checked" = result of my checker for
N = 2, 3, 4 (asynchronous, sequentially consistent) [P]. Cost = shared accesses for one uncontended lock +
unlock, formula fitted to the model's counts for N = 2..16 [P] (word-sized variables, no packing).
"(yes)" = stated by the source, not checked here; an empty cell = not established in this session.

| Algorithm (source) | Shared state | ME | DF | SF | Bypass bound, checked | Uncontended cost | Notes |
|---|---|---|---|---|---|---|---|
| "set flag, wait" (LockOne; Peterson 1981 Fig. 2) [V S6, S14] | N bits | yes | **no** (deadlock) | - | - | N + 1 | owner's protocol without the retreat |
| Owner's literal protocol (2.3) | N bits | yes | **no** (livelock) | - | - | N + 1 | livelocks in lockstep |
| One-bit, Lamport form [V S1] | N bits | yes | yes | no (core 0 only) | unbounded | N + 1 | recommended base |
| One-bit, Burns-Lynch form [V S7, S8] | N bits | yes | yes | no | unbounded | N + 2 + i | |
| One-bit, byte lanes [D] | N bytes in ceil(N/4) words | yes | yes | no | unbounded | 2 + ceil(N/4) | 3 accesses for N <= 4 |
| Dijkstra 1965 [V S4] | 2N bits + `k` | yes | yes | no | unbounded | N + 4 .. N + 9 | symmetric; tie broken by writes to `k` |
| Knuth 1966 [V* S11 Alg. 14] | N three-valued + `k` | yes | yes | yes | 1, 3, 7 (= 2^(N-1) - 1) | N + 5 .. 2N + 4 | first starvation-free solution [V S1, S9] |
| de Bruijn 1967 | as Knuth | | | | N(N-1)/2 [M] | | not read, not checked |
| Eisenberg-McGuire 1972 [V* S15] | N three-valued + `turn` | yes | yes | yes | 1, 2, 3 (= N - 1) | 2N + 7 .. 3N + 7 | rotating priority; retreat-and-retry shape |
| Bakery, Lamport 1974 [V S3] | N bits + N unbounded numbers | (yes) | (yes) | (FCFS) | not checked (unbounded state) | about 3N + 4 [D] | needs no atomic reads at all; a number can overflow |
| Peterson 1981, 2 processes [V S6] | 2 bits + `TURN` | yes | yes | yes | 1 | 4 | N = 2 only |
| Peterson n-process = "filter" [V S6 Fig. 3] | 2N - 1 variables of N values | yes | yes | yes | **unbounded** | (N-1)(N+2) + 1 | 19 accesses for N = 4, 271 for N = 16 |
| Szymanski 1988, integer flag [V S10] | N five-valued | yes | yes | yes | 2..4 (N=3), 3..6 (N=4) | 3N + 3 | see warning below |
| Lamport fast mutex 1987, Alg. 2 [V S2] | N bits + `x`, `y` | yes | yes | no | unbounded | **7** for any N | O(1) solo path; multi-writer `x`, `y` |
| Fischer (timing-based) [V S2, S9] | 1 word | by timing | | | not checked | 5 + a delay | safety depends on a delay bound |
| Lamport Three-Bit 1986 [V S1 Fig. 2] | 3N bits | yes | yes | yes | not checked | not counted | one-bit with rotating priority, no multi-writer word |
| Lamport N-Bit FCFS + one-bit [V S1 Fig. 3, Th. 7] | N^2 + N bits | yes | yes | yes | post-doorway 1, 2 (N = 2, 3) | 3N + 1 .. 4N | FCFS after the doorway |
| Black-white bakery, Taubenfeld 2004 [V* S17] | per core: choosing bit, colour bit, number 0..N; one shared colour bit | | | | not checked | about 4N + 6 [D] | bounded-space FIFO |
| Bar-David wrapper + one-bit [V S12 Alg. 3] | 2N bits + `TURN` | yes | yes | yes | 1, 5, 11 (= N(N-1) - 1) | N + 7 .. N + 8 (9..10 with byte lanes) | fairness added outside an unchanged one-bit lock |

Notes per algorithm:

- **Dijkstra 1965** is already "owner's protocol + a word that says who does not retreat": the core for which
  `k = i` keeps `c[i]` and re-checks, every other core withdraws; `k` is grabbed by whoever finds the current
  holder of `k` not interested [V S4]. No fairness.
- **Bakery**: first-come-first-served and correct even when a read that overlaps a write returns garbage
  [V S3]. The ticket grows as long as the bakery never empties; Lamport's own estimate is below 2^35 after a
  year at one entry per millisecond [V S3]. With 32-bit words and microsecond-scale critical sections a
  continuously contended lock could overflow within hours [D]; overflow breaks mutual exclusion [V S14 "Y2^32K
  bug" slide]. The black-white bakery bounds the ticket by N with one extra shared colour bit [V* S17].
- **Filter lock**: starvation-free, but a thread can be overtaken an arbitrary number of times [V S14; P].
- **Szymanski: use only the integer-flag version, and only with atomic registers.** S11 reports that the
  3-Boolean encoding of the 1988 algorithm (with the exit order printed in the paper) violates mutual exclusion
  even with atomic registers, and that the "3-bit linear wait" algorithm of his 1990 paper violates mutual
  exclusion with three threads even with atomic registers [V S11 sec. 6.4, appendix I.10, Table 1].
- **Lamport's fast mutex**: the only one with a constant solo path (5 writes + 2 reads) [V S2]. It beats the
  word-flag one-bit lock from N = 7 on, but not the byte-lane one-bit lock (3 accesses for N <= 4, 6 for
  N = 16). It starves cores irregularly in lockstep [P].
- **Fischer's algorithm** (`repeat await x = 0; x := i; delay until x = i`) is correct only if the delay
  exceeds the longest time another core can take between its test and its store [V S2 sec. 2]. Lamport notes
  that such timing assumptions are thinkable exactly in our situation (low-level routine, interrupts disabled)
  but also that with static-priority memory arbitration a memory access may have no upper time bound [V S2].
  A debugger halt of one core between test and store, a bus stall or a non-maskable interrupt breaks *safety*
  [D]. Not recommended.
- **Liveness needs a fair bus.** S11 shows that if a read of a register can postpone a write to it without
  bound, no algorithm keeps even its liveness guarantees [V S11 sec. 6.1, Table 1 columns I/A]. On a real bus
  accesses to one slave do exclude each other for a cycle, so every liveness statement here assumes that the
  interconnect grants every pending access within bounded time (open question in section 4).

### 2.6 Adding fairness while keeping the owner's shape

Because of Corollary 1 every option below leaves the mutual-exclusion argument untouched.

**(a) Turn word outside the lock: Bar-David's transformation** [V S12 Algorithm 3; S11 sec. 6.5; credited to
Y. Bar-David 1998 via Taubenfeld 2006 ex. 2.34 and Raynal 2013 sec. 2.2.2 as cited in S12]. `DLF` is any
deadlock-free lock, here the unchanged one-bit lock:

```
shared: WANT[0..N-1] bits (initially 0), TURN in 0..N-1 (any initial value)
lock(i):
    WANT[i] := 1
    repeat t := TURN until (t = i or WANT[t] = 0)     /* defer to the core whose turn it is, if it wants */
    DLF.lock(i)                                       /* set flag, check, retreat, retry, re-check */
unlock(i):
    WANT[i] := 0
    t := TURN
    if WANT[t] = 0 then TURN := (t + 1) mod N         /* executed while DLF is still held */
    DLF.unlock(i)
```

Properties with atomic registers: ME (inherited), DF, SF, and bounded bypass with the tight bound
**N(N-1) - 1** (1, 5, 11 for N = 2, 3, 4) [V S12 Theorem 4.6 and their model checking for N = 2, 3 with
Lamport's one-bit lock as `DLF`; P: same numbers, plus N = 4, for the Lamport form, the byte-lane form and the
two-lanes-per-word form]. Extra cost: N bits + one word; +1 store and +1..2 loads in `lock`, +1 store,
+2 loads and at most +1 store in `unlock`. With byte lanes `WANT[i]` and the one-bit flag can be bits 0 and 1
of the same byte: byte value 1 = want, 3 = want + flag up, 1 again after a retreat, 2 = flag up with want
already cleared (inside `unlock`), 0 = idle. Every store changes one logical bit, so this is the same algorithm;
it is the encoding of the size prototype, and the wrapper around the byte-lane lock was model-checked:
9..10 accesses per lock + unlock instead of 3 [P]. In saturated lockstep nobody starves; the shares are not
equal (worst observed share per core for N = 4: 0.43 / 0.29 / 0.14 / 0.14) [P].

**(b) Rotating priority inside the lock.**
Eisenberg-McGuire [V* S15]: each core scans from `turn` to itself, waits until that stretch is idle, then
claims ("active"), checks that no other core is active, and retreats to "waiting" and repeats otherwise; the
releasing core passes `turn` to the next non-idle core. It is "set, check, retreat, retry, re-check" with the
priority order rotated by `turn`. Bound N - 1 [P: 1, 2, 3], equal shares in saturated lockstep [P], but
2N + 7 .. 3N + 7 accesses and three-valued flags. Lamport's Three-Bit Algorithm is the one-bit algorithm with
the scan order rotated by per-process bits, lockout-free without any multi-writer word [V S1 sec. 3.4,
Theorem 5]; more code (cycle computations), not checked here.

**(c) FCFS doorway in front of the lock** [V S1 Figure 3, Theorem 7]. A core first records who already
announced (`y` bits) and adjusts one pair bit per other core, announces itself, waits for those recorded
before it, then runs the one-bit lock. Post-doorway bypass N - 1 (checked: 1, 2 for N = 2, 3) [P]. Word-flag
cost 3N + 1 .. 4N. A byte-lane adaptation of mine (one byte per core holding the `y` bit, the one-bit flag and
the pair bits; N <= 4) needs only 5..6 accesses and passed ME / DF / SF / post-doorway bypass N - 1 for
N = 2, 3; N = 4 exceeded the checker's 12-million-state limit and is **unverified** [D, P `out_fcfs.txt`].
Cheaper and fairer than (a), but more code and not vetted in the literature in this packed form.

**(d) Per-core different back-off delays** (core `i` idles `base + i * mult` ticks after a retreat) [P,
`out_lockstep.txt`, `out_det.txt`]:

| Finding (abstract lockstep model, N = 2..4, (base, mult) in {(0,1),(1,1),(0,2),(1,2),(0,3),(2,3)}) |
|---|
| With a fixed arbitration order no lockstep livelock cycle exists for any tested parameter pair. |
| With an arbitration order that may change per tick a livelock cycle exists for (0,1) and (0,2) at N = 3 and for five of the six pairs at N = 4. |
| In the asynchronous model it is still not deadlock-free (delays mean nothing there). |
| Starvation is common: e.g. (0,1): core 1 never acquires in 61 of 61 saturated runs at N = 3; cores 1-3 never acquire in 369 of 369 at N = 4. |

Delays turn a certain livelock into "works if the timing table fits": the result depends on instruction
timing, wait states and arbitration, and has to be re-verified per board and per compiler version. The
asymmetric rule of 2.4 is the limit case that needs no tuning: the lower core's delay is zero and the higher
core's delay lasts exactly until the lower flag drops.

**(e) Fair spinlocks above an unfair guard** [D]. If the low-level lock only guards emulated atomic
operations (2.11), kernel spinlocks can be ticket locks: draw a ticket with an emulated fetch-add, poll the
"now serving" word with plain loads, release with a plain store of ticket + 1 (single writer). Ticket
spinlocks are also in use where atomics exist [V* H4]. FIFO order for the long-held kernel
locks at 8 bytes per lock; the guard itself is held for a handful of instructions.

**Rule that makes the unfair default tolerable** [D]: no loop may take the guard on every iteration while it
waits for *another core's* progress. Waiting must poll with plain loads (test-and-test-and-set). The existing
kernel loops already have this shape [R `kernel/kw_internal.h` `kw_lock`, `kw_raw_lock`; `kernel/kw_smp.c`
wait loop]. A compare-and-swap retry loop is fine: an emulated CAS fails only when somebody else changed the
word.

### 2.7 Memory-model requirements

#### 2.7.1 Where barriers go

```
lock:    F[me] := 1
         MB (a)      /* store -> load: my flag is visible before I read theirs. The essential one. */
         ... read the other flags, retreat / wait / retry ...
         MB (b)      /* the flag loads are done before any access of the critical section */
unlock:  MB (c)      /* critical-section accesses are done before the release store is visible */
         F[me] := 0
         MB (d)      /* only needed so that an emulated "sequentially consistent" operation is
                        ordered before the caller's following plain loads (2.11) */
```

Measured need for (a) [P `host/hostlock.c`, Apple M5 Max, clang -O2, 2 000 000 lock/unlock pairs per thread
around a non-atomic `counter = counter + 1`]: with a full fence after `F[me] := 1` the counter is exact for
N = 2 and N = 4; without it 746 784 of 4 000 000 (N = 2) and 1 516 026 of 8 000 000 (N = 4) increments were
lost and 463 / 3720 overlaps were seen directly.

#### 2.7.2 Arm M-profile

| Fact | Source |
|---|---|
| ARMv6-M and ARMv7-M mandate only a weakly ordered model. For two accesses to Normal memory at different addresses no observation order is guaranteed; a barrier is required where another observer depends on the order. | [V A1 sec. 2.2, Table 3; A3 A3.7, Figure A3-8] |
| DMB: all explicit memory accesses before it are observed before any explicit access after it. ARMv7-M supports only the system-wide form. | [V A3 A3.7.3, A7.7.32] |
| DMB encoding T1 (valid for ARMv6-M and ARMv7-M): `0xF3BF 0x8F5x`, `x` = option; `SY` = `1111`, so `DMB SY` = `F3BF 8F5F`. Other option values are reserved, execute as `SY`, and software must not rely on that. | [V A3 A7.7.32]; [P objdump shows `f3bf 8f5f dmb sy`] |
| GCC's `__atomic_thread_fence` and its atomic load/store expansions emit `dmb ish` on Cortex-M (a reserved option value). Write `kw_arch_mb()` as `dmb sy` in inline assembly instead. | [P `cc/builtins.c`] |
| Cortex-M0: no write buffer; all loads and stores complete in program order; "all use of DMB is redundant" on this implementation. Same statement for Cortex-M0+. | [V A1 sec. 3.5, 4.18] |
| Cortex-M3/M4: loads and stores complete in program order even when the first is buffered; DMB redundant on these implementations. Arm still recommends barriers for semaphores/mutexes, and says the "no error without DMB" statement is not guaranteed when the processor has a cache or the software is used in a multi-core system. | [V A1 sec. 3.5, 4.19] |
| A barrier cannot see write buffers outside the processor (bus bridges). | [V A1 sec. 3.3 "External factors", 3.6] |
| Cortex-M0 cycle counts at zero wait states: LDR/STR/LDRB/STRB 2; conditional branch 1 or 3 (taken); B 3; BL 4; BX 3; CPSID/CPSIE 1; MRS/MSR 4; DMB/DSB/ISB 4; PUSH/POP 1+N (POP with PC 4+N). | [V A2 Table 3-1] |
| ARMv6-M instruction set: all 16-bit Thumb instructions of ARMv7-M except CBZ, CBNZ, IT, plus the 32-bit BL, DMB, DSB, ISB, MRS, MSR. No LDREX/STREX on Cortex-M0/M0+. | [V A2 sec. 3.3; A1 sec. 4.19] |
| ARMv7-M exclusives across processors need Shareable memory and a global monitor with one state machine per processor. | [V A3 A3.4, A3.7.1] |
| Cortex-M7 has only a local exclusive monitor; software must avoid exclusive accesses to shared memory if no global monitor covers the region (BusFault path described). | [V A4 sec. 2.5, AHBP exclusive section] |
| Cortex-M7 store buffer: committed stores wait in it; stores to Normal memory can be merged; writes to Normal memory can be performed **out of order** when there is no address dependency; a load from non-cacheable Normal memory may be answered from the store buffer without any bus read. Device and Strongly-ordered stores are not merged. | [V A4 sec. 1.2.8, 5.3 Table 5-2, "Normal write merging", "Non-cacheable reads"] |
| Cortex-M7: by default only Normal **Non-shareable** memory is cached; Shareable Normal memory is not cached unless `CACR.SIWT = 1`. | [V A4 sec. 5.3] |
| Single-copy atomic accesses in ARMv7-M: all byte accesses, halfword accesses to halfword-aligned and word accesses to word-aligned locations. LDM/STM/PUSH/POP are sequences of word accesses, may be restarted after an exception, and are stated to be unsuitable for software synchronisation writes. | [V A3 A3.5.3] |

Consequences [D]:

- Cortex-M0/M0+/M3/M4 on a bus without caches: barriers (a)-(d) change nothing in practice but are what the
  architecture asks for; each costs 4 bytes and, on M0, 4 cycles. Keep them by default; a board may compile
  them out for these four cores with A1 as justification (saves 16 bytes and 16 cycles per emulated
  operation, 2.11).
- Cortex-M7 (and any core with a store buffer): (a) is mandatory in practice (a load of another core's flag
  may be issued while my flag store still sits in the store buffer), (c) is mandatory (the release store may
  otherwise reach memory before a critical-section store), (d) is mandatory for emulated sequentially
  consistent operations. Put the flag words and every word shared between cores in a region that is not
  cached: Shareable with `CACR.SIWT = 0`, or explicitly non-cacheable. Not in a TCM: TCMs behave as
  Non-shared memory, and reads can be performed out of order with respect to buffered writes [V A4 sec. 5.6
  and the TCM interface section].
- The same "not cached" rule applies to *all* kernel data shared between Cortex-M7 cores, not only to lock
  flags (no cache-coherency mechanism between cores was found in A4). Open question in section 4.

#### 2.7.3 RISC-V

| Fact | Source |
|---|---|
| RVWMO is the base memory model. Its preserved-program-order rules order a store before a later load only for overlapping addresses, explicit synchronisation (rule 4: a FENCE that orders them; acquire/release annotations; LR/SC pairs), or dependencies. A store followed by a load of a *different* address may be reordered. | [V* R1 `rvwmo.adoc`] |
| FENCE: no other hart or device can observe any operation of the successor set after the FENCE before any operation of the predecessor set before it. Simple implementations may ignore the predecessor/successor fields and always perform a conservative fence. FENCE is part of base RV32I (an implementation that needs none may treat it as a NOP). | [V* R1 `rv32.adoc`] |
| Encoding: major opcode bits [6:2] = 0x03, [1:0] = 3 (0x0F), funct3 = 0, fields `fm[31:28]`, `pred[27:24]`, `succ[23:20]`. `fence.tso` = fm 8, pred 3, succ 3. Hence `fence rw,rw` = `0x0330000F`, `fence.tso` = `0x8330000F`. | [V* R2]; the two 32-bit values are derived from those fields [D] |
| The manual maps C `atomic_thread_fence(memory_order_seq_cst)` and Linux `smp_mb()` to `fence rw,rw`. | [V* R1 `mm-explanatory.adoc`] |
| Ztso makes every fence redundant except those with both predecessor-write and successor-read set, i.e. exactly the store-to-load fence this lock needs. | [V* R1 `ztso.adoc`] |
| The A extension = Zalrsc (LR/SC) + Zaamo (AMO). Without it there is no atomic read-modify-write instruction. | [V* R1 `a-st-ext.adoc`, `zalrsc.adoc`] |

Consequence [D]: `kw_arch_mb()` = `fence rw,rw` at (a)-(d). On simple in-order cores it is cheap or a NOP.
Interrupt masking with one instruction (`csrrci` on `mstatus.MIE`) is [M]. What GCC emits for `__atomic_*`
on RV32 without A could not be tested (no RISC-V compiler on this machine): UNVERIFIED.

#### 2.7.4 Where the flags live, and why a byte per flag is safe

1. **Shared, uncached, real RAM** visible at the same address (or with a known alias) from every core. Not a
   core-private memory, not a TCM, not a cacheable region (2.7.2).
2. **One flag per byte or per word, never per bit.** Setting one bit of a shared word is a read-modify-write of
   the word: exactly the operation that is not available. A C bit-field or `word |= bit` on a shared flag word
   silently loses other cores' updates.
3. **A byte store does not touch its neighbours on AHB.** `HSIZE` gives the transfer size (000 = byte,
   001 = halfword, 010 = word) [V A5 Table 3-2]. For a transfer narrower than the bus only the addressed byte
   lanes are active: a byte at address offset 0/1/2/3 uses `DATA[7:0]` / `[15:8]` / `[23:16]` / `[31:24]` on a
   32-bit little-endian bus, the manager drives only those lanes and the subordinate takes write data from the
   correct lanes [V A5 sec. 6.1.1, 6.2.1, Table 6-1]. A RAM behind such a bus therefore writes only the
   addressed byte; the core does not read and re-write the word. Architecturally every byte access is
   single-copy atomic [V A3 A3.5.3]. AXI uses per-byte write strobes; the Cortex-M7 asserts `WSTRB` so that
   only the bytes written by the instruction are updated [V A4 sec. 5.4 "Non-cacheable ... writes"].
4. **Caveats to confirm with the hardware team** [D]: (i) the RAM (or its wrapper) must have per-byte write
   enables. A memory with word-wide ECC has to read-modify-write the word internally for a byte store; that is
   still safe only if this happens inside one bus transfer of a single-port slave. (ii) Regions that accept
   only word accesses cannot hold byte flags (example: the RP2040 processor supports only word-size accesses
   in its IOPORT address range [V H1, processor chapter, IOPORT description]). If either point is doubtful use one full word
   per flag: the algorithm is the same, the cost becomes N + 1 accesses.
5. **Not through a bit-band alias.** The optional bit-band of Cortex-M3/M4 is not part of the architecture;
   Cortex-M0/M0+ have none unless a bus wrapper adds it [V A1 sec. 4.3]. A write through the alias is a
   read-modify-write of the underlying word performed by the processor on the bus [M]; whether that is atomic
   against another core depends on the interconnect honouring the locked transfer (`HMASTLOCK`: a subordinate
   reachable by several managers must implement it [V A5 sec. 3.3]). Do not rely on it.
6. **C-level rules** [D]: access flags only through tiny accessors (`volatile` byte store, `volatile` word
   load, or assembly). Check the disassembly once per compiler: the flag store must be a single `strb`/`str`
   (or `sb`/`sw`), never folded into `stm`/`push`-style multi-word stores [V A3 A3.5.3 note]. Read the word
   through a union with the byte array (not through a cast). Lane masks depend on endianness (`#error` on
   big-endian until someone needs it). On the host build use relaxed atomic load/store for the same accessors
   so that thread sanitizers stay quiet.

### 2.8 Interrupts, faults, debug, reset

| Rule | Why |
|---|---|
| Mask local interrupts **before** the first flag store and unmask **after** the release store. | The flag belongs to the core, not to the thread. An interrupt handler on the same core that ran the protocol would find its own core's flag already up, see all *other* flags down and "acquire" while the interrupted code is inside: mutual exclusion is broken silently (not a deadlock, as with a test-and-set lock). Its unlock would then clear the flag under the interrupted owner. |
| Debug builds: assert `F[me] == 0` at lock entry. | Catches recursive use and a missing interrupt mask at the cost of nothing extra on the bus (the snapshot contains the own lane). [D] |
| The thread must not migrate between lock and unlock. | Guaranteed by the interrupt mask (no context switch). Core id is read after masking [R: `kw_port_core_id()` is documented "valid with interrupts masked"]. |
| With `KW_CFG_KERNEL_IRQ_PRIO != 0` (BASEPRI masking [R `port/armv7m/kw_port.h`]) interrupts above the kernel level stay enabled. They must never use kw atomics or locks when the backend is SWLOCK/SYNCLOCK, **or** the guard must mask with PRIMASK regardless. | With native LDREX/STREX such handlers could use atomics safely; with an emulated layer they would re-enter the guard. Cortex-M0 has no BASEPRI [M]. |
| NMI and HardFault handlers must not take the guard or any software lock. The fatal path needs a lock-free "panic" route. | They cannot be masked; same re-entrancy as above. |
| Halting one core in a debugger while it holds its flag stops every other core that needs the lock, with interrupts masked. Use cross-triggered halt of all cores, or accept it. | busy-wait with interrupts off. [D] |
| A core that is reset alone while its flag is up blocks the others for ever. Either reset all cores together, or the reset path clears that core's flag in every lock. | The one-bit algorithm is "fail safe" only if a failed process returns its variable to 0 [V S1 sec. 2.4, Theorem 3]. With per-object locks the set of flags is not enumerable, with one global guard it is one byte. [D] |
| Flags are zeroed once, before the second core starts; never re-initialised afterwards. | |
| Boot stages that run on one core use the UP backend (no flags). | [D] |

### 2.9 One global low-level lock versus per-object locks; ordering

- **The guard is a leaf lock** [D]: taken inside one emulated atomic operation and released before it returns;
  never held while acquiring anything else; critical section = straight-line code without calls or loops.
  It is not re-entrant: a nested `lock` would see its own flag, "succeed", and the inner `unlock` would drop the
  flag under the outer holder.
- **Kernel lock order stays as it is**: kernel lock, then object lock [R `kernel/kw_internal.h` comment];
  the guard is below both. Lock ordering rules are unaffected by the lock algorithm: a retreat in the one-bit
  algorithm gives up an *attempt*, never a lock that is already held, so it cannot create or remove a
  circular wait.
- **Two ways to build kernel spinlocks** [D]:

| | A. Word + emulated conditional test-and-set under the single guard | B. Each spinlock is its own flag lock |
|---|---|---|
| Lock body | `uint32_t locked` | N flag bytes: 4 bytes for N <= 4 (same size as today's `kw_spinlock_t` [R `include/kw/kw.h`]), 4 * ceil(N/4) otherwise |
| Uncontended acquire | guard lock + load + store + guard unlock: 5 bus accesses for N <= 4, about 120 cycles on Cortex-M0 incl. interrupt mask (2.11.3) | 2 bus accesses, about 58 cycles on Cortex-M0 incl. interrupt mask (2.11.3) |
| Release | plain store | plain byte store |
| Contention between unrelated locks | all acquisitions serialise through the one guard | none |
| Works with SYNCLOCK when only a few hardware cells exist | yes | no (needs a cell per lock) |
| Waiting | plain loads of `locked` (TTAS) | plain loads of the flag word |
| Fairness | whoever wins the guard after the release | biased to low core numbers per lock; a turn word costs +4 bytes per lock |

  For SWLOCK, B is smaller in time and equal in RAM for N <= 4; A keeps one mechanism for both backends.
  A hybrid is possible because both hide behind `kw_raw_lock()` / `kw_raw_unlock()`.

### 2.10 Hardware lock IP ("synclock")

**Assumption used in these notes (NOT a specification):** reading the lock register returns 1 exactly once and
then 0 until the owner writes the register. The real register description is unknown.

Public analog on a dual Cortex-M0+ chip (the same "no LDREX/STREX" situation), RP2040 [V H1 sec. 2.3.1.3 and
SIO register list]:

| Item | RP2040 value |
|---|---|
| Number of locks | 32, one register each, `SPINLOCK0`..`SPINLOCK31` at SIO offsets 0x100..0x17c (SIO base 0xd0000000) |
| Claim | read: non-zero if the lock was claimed by this read, zero if it was already claimed; the success value is `1 << lock number` |
| Release | write of any value |
| Simultaneous claims in one clock cycle | core 0 wins (fixed priority, i.e. the same asymmetric choice as 2.4) |
| Debug view | `SPINLOCK_ST` at offset 0x05c: bitmap of all locks (1 = locked) |

The Linux hardware-spinlock framework exists for a related purpose (mutual exclusion between heterogeneous
processors that share memory but have no common operating-system lock); a driver supplies "try once" and
"release", plus an optional relax hook, and the caller must not sleep while holding the lock [V* H3]. Polarity is vendor-specific: at least one other vendor's lock
register returns 0 on success [M]. The pico-sdk implements the compiler's `__atomic_*` library calls on
ARMv6-M under one such hardware lock (`PICO_SPINLOCK_ID_ATOMIC`) [V* H2]: the design of 2.11 with a hardware
cell as the guard.

Interface to build now [D]: `bool kw_hwlock_try(cell)` and `void kw_hwlock_release(cell)` as the only two
functions that touch the register; everything else (interrupt mask, spin with relax, emulated atomics) is
shared with SWLOCK. Things to ask for when the specification arrives: number of cells; value and polarity on
success; who may release (any core or only the claimant); reset state; tie-break for same-cycle reads and
whether it can starve a core; whether a debugger memory read claims the lock (a read with a side effect
usually does); access size and wait states; whether the cell records the owner.

### 2.11 Emulated atomic operations on one guard

#### 2.11.1 What the compiler does without us [P `cc/builtins.c`, arm-none-eabi-gcc 13.3.1, -Os -mthumb]

| Builtin (32-bit object unless noted) | Cortex-M0 / M0+ | Cortex-M3 / M4 / M7 |
|---|---|---|
| `__atomic_load_n`, seq_cst | inline `dmb ish; ldr; dmb ish` | same |
| `__atomic_load_n`, relaxed | inline `ldr` | same |
| `__atomic_store_n`, seq_cst | inline `dmb ish; str; dmb ish` | same |
| `__atomic_store_n`, release | inline `dmb ish; str` | same |
| `__atomic_exchange_n` | call `__atomic_exchange_4` | inline LDREX/STREX loop between `dmb ish` |
| `__atomic_compare_exchange_n` | call `__atomic_compare_exchange_4` | inline LDREX/STREX |
| `__atomic_fetch_add` / `add_fetch` | call `__atomic_fetch_add_4` | inline LDREX/STREX |
| `__atomic_fetch_or` / `fetch_and` | call `__atomic_fetch_or_4` / `__atomic_fetch_and_4` | inline LDREX/STREX |
| `__atomic_test_and_set` (byte) | **inline `ldrb; strb`: not atomic, no call, no diagnostic** | inline LDREXB/STREXB |
| `__atomic_always_lock_free(4, 0)` | 0 | 1 |

Three consequences:

1. On ARMv6-M the compiler inlines atomic **stores** as plain stores but routes read-modify-write to library
   functions. If those functions take a lock, an inlined store can land between their load and their store and
   be lost. Example: `x = 5`; core A runs fetch-add(1) under the lock and has read 5; core B's inlined store
   writes 100; A writes 6. No sequential order explains 6. On one core with interrupts masked this cannot
   happen; across cores it can. (pico-sdk defines `__atomic_store_4` for ARMv6-M [V* H2], but this compiler
   does not call it for a 4-byte store.)
2. `__atomic_test_and_set` / C11 `atomic_flag` is silently non-atomic on Cortex-M0 with this compiler.
3. On Cortex-M3/M4/M7 everything becomes LDREX/STREX, which is only correct between cores if the SoC has a
   global exclusive monitor (2.7.2). I know of no compiler option that turns these into calls on 32-bit Arm
   [M].

Therefore kernel, drivers and modules must use the kw atomic layer, never the builtins directly, whenever the
backend is not NATIVE. Not providing `__atomic_*_4` symbols at all turns accidental builtin read-modify-write
use on Cortex-M0 into a link error (the non-atomic `test_and_set` and the inlined stores still need a source
check, e.g. a grep in the build).

#### 2.11.2 Rules for the emulated layer [D]

| # | Rule | Reason |
|---|---|---|
| 1 | operation = mask interrupts, guard lock, load, compute, (store), guard unlock, restore interrupts | atomic against other cores (guard) and against handlers on this core (mask) |
| 2 | **Every store to a word that is also a target of an emulated read-modify-write goes through the guard.** | the lost-store race of 2.11.1 |
| 3 | A plain word load is a correct atomic load. | it returns the value before or after a guarded update, both linearisable; word loads are single-copy atomic |
| 4 | Exception to rule 2, spinlock words: acquire with a **conditional** test-and-set under the guard (store 1 only if 0 was read); release with a plain store of 0. | When the test reads 0 there is no owner, so no plain store can interleave. With an *unconditional* exchange the sequence "A reads 1; owner B stores 0; A stores 1; A returns 'was 1'" leaves the lock set with no owner: every core spins for ever. |
| 5 | Other exceptions to rule 2 need a written argument: single-writer words that nobody updates with read-modify-write (ring indices, hints), or protocols where no read-modify-write can run at the time of the store. | |
| 6 | The operation ends with barrier (d) of 2.7.1. | "store then load another word" handshakes built from these operations (e.g. raise a waiter count, then re-read the state) need store-to-load order |
| 7 | No emulated operation in NMI/HardFault or in interrupts that the guard's mask does not block (2.8). | re-entrancy |
| 8 | Waiting loops poll with plain loads; only the attempt takes the guard. | 2.6 last paragraph |

Semantics kept: compare-and-swap loops, counters, bit sets behave exactly as with native atomics (same
results, same ABA behaviour). What changes: the operations are blocking, not lock-free (bounded by guard
fairness), and roughly an order of magnitude slower (2.11.3).

#### 2.11.3 Shape and measured size [P `cc/swlock.c`]

Two out-of-line functions cover every operation:

```
uint32_t kw_atomic_update(uint32_t *p, uint32_t and_mask, uint32_t xor_mask, uint32_t add);
    /* new = ((old & and_mask) ^ xor_mask) + add ; returns old */
uint32_t kw_atomic_cas_val(uint32_t *p, uint32_t expect, uint32_t desired);
    /* stores desired only if *p == expect ; returns the value found */
```

| Operation | and_mask | xor_mask | add |
|---|---|---|---|
| exchange(v), guarded store(v) | 0 | v | 0 |
| fetch_add(v) / fetch_sub(v) | ~0 | 0 | v / -v |
| fetch_or(v) | ~v | v | 0 |
| fetch_and(v) | v | 0 | 0 |
| fetch_xor(v) | ~0 | v | 0 |
| test-and-set of a lock word | use `kw_atomic_cas_val(p, 0, 1) == 0` | | |

Code size, -Os, 4 cores (bytes):

| Piece | Cortex-M0 | Cortex-M3 | RAM |
|---|---|---|---|
| guard, one-bit, one word per flag: lock / unlock | 76 / 24 | 76 / 24 | 4 * N |
| guard, one-bit, byte lanes: lock / unlock | 64 / 20 | 64 / 20 | 4 (N <= 4) |
| guard, owner's literal protocol, byte lanes: lock / unlock | 44 / 20 | 44 / 20 | 4 |
| guard, Bar-David turn + one-bit, byte lanes: lock / unlock | 104 / 64 | 104 / 60 | 8 |
| `kw_atomic_update` | 60 | 52 | |
| `kw_atomic_cas_val` | 50 | 46 | |

Whole emulated layer on Cortex-M0: 194 bytes with the asymmetric byte-lane guard, 278 bytes with the turn
wrapper (+84 bytes, +4 bytes RAM). The asymmetric rule costs 20 bytes more than the literal protocol. Each
`dmb sy` is 4 bytes; the four barriers are 16 bytes of the guard.

Cycle estimate, Cortex-M0, zero wait states, no contention, from the prototype's disassembly and Table 3-1
[V A2 + P]: guard lock 40 + 4 for the call; guard unlock 16 + 4; a complete `kw_atomic_update` about 120
cycles (of which the four barriers 16, the interrupt mask/restore 9, the core-id call an assumed 9). A direct
spinlock acquire of kind B (2.9) is about 58 cycles including interrupt masking. A native LDREX/STREX update on
Cortex-M3 is of the order of 15 cycles [M]. Because every emulated read-modify-write costs about 120 cycles,
single-writer counters updated under a lock (e.g. the two increments of the time sequence counter [R
`kernel/kw_kernel.c` `now_seq`]) are worth converting to plain load + store when the backend is emulated.

#### 2.11.4 Places in the current sources that break under emulation unless adapted [R]

| Place | Pattern today | Under an emulated backend |
|---|---|---|
| `kernel/kw_internal.h` `kw_lock`, `kw_raw_lock`; `kernel/kw_kernel.c` `kw_spin_lock` | `exchange(&word, 1)` in a loop + plain-load spin; release = store 0 | must become the conditional test-and-set of rule 4 (or lock kind B). An unconditional emulated exchange deadlocks. |
| `kernel/kw_kernel.c` line 829 (`kw_kernel_start`) | releases the kernel lock by a direct store | route through the same unlock primitive |
| `fw/kw_work.c` `pending` | `exchange(&pending, 1)` to submit, plain `store 0` by the worker and by cancel | lost-store race: a clear can be overwritten by a concurrent submit that already read 1, leaving `pending = 1` with the work not queued: it can never be submitted again. Use a guarded store, or test-and-set by `cas(0, 1)`. |
| `kernel/kw_smp.c` `call_remaining` | plain store of the mask, later `and_fetch` from other cores' handlers | safe by protocol (no handler can run before the IPIs are raised), but only by that argument; a guarded store is simpler |
| `kernel/kw_sync.c` semaphore fast path | CAS loops on `count`; waiter count raised before the last look at `count`, and `count` raised before the look at the waiter count | works unchanged with emulated CAS/add **if** rule 6 (barrier after each emulated operation) holds; this is a store-then-load handshake |
| `kernel/kw_ipc.c` ring `head` / `tail`, `kernel/kw_kernel.c` `expire_hint` | store + load only | plain accesses are fine (rule 5) |
| `include/kw/kw_atomic.h` | every function is a compiler builtin | becomes the backend switch; `kw_atomic_set` must be a guarded store in emulated backends |

### 2.12 Testing such a lock on a host

**(a) Model checking the algorithm** [P, built: `mc/mutex_mc.py`].
- Each algorithm is a step function `(core, local state, shared tuple) -> (local', shared', entered)` with at
  most one shared access per step. The checker enumerates all interleavings (examples: Lamport's fast mutex
  at N = 4 has 356 080 states and takes 2 s; the FCFS layer at N = 3 has 460 480 states and takes 4.5 s; the
  14 algorithms of `run1.py` at N = 4 take 10 s together).
- ME: no reachable state with two cores in the CS. DF: no cycle, in the graph without "enter" edges, in which
  every core has a step and some core is trying (Tarjan SCC). SF for core `p`: same with only `p`'s enter
  edges removed and `p` trying. Bounded bypass: longest path counted in entries of others inside the
  "`p` is trying" subgraph; a cycle containing such an entry means unbounded.
- Lockstep: a second graph whose edge is one tick = one step of every core, composed in an arbitration order
  (each fixed permutation, or any permutation per tick). A cycle of ticks without an entry while somebody is
  trying = lockstep livelock; a cycle in which `p` tries and never enters = lockstep starvation. Deterministic
  runs (fixed order, fixed start offsets, fixed "think" time) stop when the global state repeats, which
  *proves* the periodic behaviour.
- What it does not cover: real instruction timing (see c), weak memory (the model is sequentially
  consistent; the barrier placement is argued in 2.7 and tested in b), N > 6.
- Suggested use in kw-rtos: keep the checker as a Python test (standard library only, as the frame requires)
  with the shipped variants (asymmetric byte-lane lock, turn wrapper, and the literal protocol as an expected
  failure) for N = 2, 3, 4, plus one negative control (the lock without the wait must fail DF).

**(a') Systematic testing of the real C code** [D, not built]. Compile the lock source for the host with
the flag accessors redirected to hooks that yield to a test scheduler (threads passing a baton, or
`ucontext`). The scheduler enumerates schedules depth-first with a bound on the number of steps, and also runs
the exact lockstep schedules (round-robin, one access per core per round, all start offsets and all fixed
arbitration orders), detecting repetition of the global state. This checks the C that ships, not a
transcription of it.

**(b) Real host threads** [P, built: `host/hostlock.c`].
- Finds: missing or misplaced fences (2.7.1: hundreds of thousands of lost updates within milliseconds on
  arm64; the test must include this negative control to prove that it can fail), wrong masks, wrong unlock.
- Cannot find: the lockstep livelock (2.3) or resonance starvation; host scheduling noise hides both. It does
  show the bias: with N = 4, thread 0 never retreated while thread 3 retreated up to 209 979 times in a row.
- In the kw-rtos simulation port a "core" is a host thread [R `port/sim/kw_port.h`]; a thread can be
  descheduled by the host while holding the guard, which never happens on the target with interrupts masked.
  Waiters must yield (`kw_port_cpu_relax` is `sched_yield` in the simulation [R `port/sim/kw_port.c`]), and the
  whole existing suite (1/2/4/16 cores) should run once per backend (NATIVE, SWLOCK, SYNCLOCK model).

**(c) Instruction-level multi-core simulator in lockstep** [D, not built; the frame plans an ARMv6-M
simulator in Python].
- N CPU instances share one memory image. Advance all cores cycle by cycle with the cycle costs of
  [V A2 Table 3-1]; place the bus access of a load/store in a defined cycle of the instruction; when two cores
  access the same slave in one cycle apply the arbitration under test (fixed priority, round robin) and, if
  the bus is single-layer, stall the loser for a cycle.
- The whole machine is deterministic: hash (all registers, all PCs, shared memory, pending stalls) each cycle.
  A repeated state with no acquisition in between is a proven livelock; a repeated state in which core `p`
  never acquired is proven starvation.
- Sweep: all start offsets in 0..P-1 cycles (P = longest loop period of the lock code), all arbitration
  orders, wait-state settings 0..2, and "think" code of different lengths between unlock and the next lock.
- Check ME with the workload itself: the critical section does a non-atomic load-add-store on a shared counter
  and sets/clears an "inside" marker; compare the final count.
- This is the test that decides whether the unfair default is acceptable for 3 and 4 cores (2.4 table) and
  that must be re-run when the compiler or the lock source changes, because the outcome depends on instruction
  timing.

## 3. Recommendations for kw-rtos

Tagged [D] throughout; the open decision of the design frame (default and variants of the software lock) is
addressed in R1-R4.

**R1. Default software lock = the one-bit algorithm in Lamport's form** ("ASYM"): set my flag; barrier; look
at the others; alone = acquired; a lower-numbered flag is up = give my flag up myself, wait until no
lower-numbered flag is up, take it again and re-check everything; only higher-numbered flags are up = keep
the flag and look again. Reasons: mutual exclusion by the flag principle for any N; deadlock-free under every
schedule including every lockstep schedule (proof in the literature; enumeration for N <= 4 with word flags
and N <= 6 with byte lanes); N flags is the proven minimum; it is the owner's protocol with one changed
condition; smallest correct code (84 bytes for lock + unlock on Cortex-M0). Never drop the wait after the
retreat.

**R2. Store the flags as bytes, four per 32-bit word** (`ceil(N/4)` words per lock): 3 bus accesses per
uncontended lock + unlock for N <= 4 instead of N + 1, and a lock fits in the 4 bytes that `kw_spinlock_t`
has today. Fall back to one word per flag if the RAM cannot write single bytes atomically (2.7.4 item 4).

**R3. Fairness as a build option, on by default for 3 or more cores**: Bar-David's turn wrapper around the
unchanged ASYM lock (`WANT` bit in the same byte, one `TURN` word). Bounded bypass N(N-1) - 1, published and
model-checked; +84 bytes and +4 bytes RAM on Cortex-M0, 9..10 instead of 3 accesses. For 2 cores keep it off
(resonance starvation needs a re-request within about 2 ticks). Revisit the 3-core default after the
instruction-level lockstep measurements (2.12 c). Stronger alternatives if needed later: Eisenberg-McGuire
(bound N - 1, about 3N accesses) or the FCFS doorway (2.6 c).

**R4. Other variants only as documented, non-default options**: "LITERAL" (everyone retreats) is safe but
livelocks in lockstep in most or all phase combinations; ship it, if the owner wants it selectable, with a
build-time warning and with the model-checker test that shows the livelock. "DELAY" (literal + per-core
back-off) only together with an instruction-level lockstep verification for the specific board. Not
recommended at all: timing-only algorithms (Fischer), the filter lock (O(N^2), unbounded bypass), the bakery
with 32-bit tickets, any bit-encoded Szymanski variant.

**R5. Barriers**: one primitive `kw_arch_mb()` = `dmb sy` (inline assembly, not the compiler builtin) /
`fence rw,rw` / host full fence, at the four places of 2.7.1. Mandatory on Cortex-M7 and on any core with a
store buffer; kept by default elsewhere; a board option may remove them on Cortex-M0/M0+/M3/M4.

**R6. Flag and shared-data placement**: a dedicated section in shared, uncached RAM; on Cortex-M7 a Shareable
or non-cacheable MPU region, never a TCM; no bit-band, no bit-fields; flag accessors as the only code that
touches the lanes; disassembly check for single byte/word stores.

**R7. Interrupt discipline**: lock entry masks all interrupts that may call kw code (PRIMASK on Cortex-M0);
debug assertion "my flag is 0 at entry"; no kw atomics or locks from NMI/HardFault; document the
debugger-halt and single-core-reset behaviour (2.8).

**R8. Atomic layer**: implement `kw_atomic_update` + `kw_atomic_cas_val` out of line under ONE guard
(software lock or one synclock cell); plain loads; guarded stores by default; conditional test-and-set +
plain release for lock words; barrier at the end of every emulated operation. Do not export `__atomic_*_4`.
Adapt the places listed in 2.11.4 when moving the kernel behind the layer. Ban `__atomic_test_and_set` and C11
`atomic_flag` on Cortex-M0 builds. The NATIVE backend is legitimate on a multi-core SoC only if that SoC
documents a global exclusive monitor over the shared RAM (Arm) or working LR/SC across harts (RISC-V);
otherwise Cortex-M3/M4/M7 need SWLOCK or SYNCLOCK just like Cortex-M0.

**R9. Spinlocks**: prefer kind B of 2.9 (each spinlock is its own byte-lane flag lock) for the SWLOCK
backend with N <= 4 (same RAM, about half the cycles, no serialisation through the guard); kind A for
SYNCLOCK with few cells. Keep both behind `kw_raw_lock` / `kw_raw_unlock`. If the kernel lock needs FIFO
order, use a ticket lock on emulated fetch-add (2.6 e) rather than a fairness wrapper per lock.

**R10. Synclock**: build only `try` / `release` + a host model with configurable polarity and tie-break; the
register behaviour stays a marked assumption until the specification exists (questions in 2.10).

**R11. Tests**: (1) the model checker as a standard-library Python test over the shipped variants and
negative controls; (2) the existing kernel suite on the simulation port once per backend; (3) a host-thread
stress test with a "no fence" negative control; (4) when the ARMv6-M simulator exists, the lockstep sweep of
2.12 c, including a bypass counter per core; (5) optionally the systematic scheduler of 2.12 a' on the real C
source.

## 4. Open questions / unverified items

| # | Item | Status |
|---|---|---|
| 1 | Synclock register behaviour, polarity, number of cells, release rights, same-cycle tie-break, debugger-read side effect | UNKNOWN; the "read returns 1 exactly once" pattern is an assumption. RP2040 is only an analog. |
| 2 | Interconnect of the target SoCs: single-layer or multi-layer, arbitration policy (fixed priority can make a bus access wait without bound [V S2 remark]), wait states on the RAM that holds the flags | UNKNOWN; every liveness statement assumes bounded bus access time. |
| 3 | Does the shared RAM write single bytes atomically (byte write enables; ECC granularity; dual-port access)? | UNKNOWN; decides R2. |
| 4 | Real instruction-timing behaviour of the ASYM lock for 3 and 4 cores (how long can the highest core be bypassed under realistic kernel load?) | Only the abstract one-access-per-tick model was run. Needs 2.12 c. |
| 5 | Maximum core count on real chips. The source default is 16 and allows 32 [R `include/kw/kw_config.h`]; the byte-lane lock then needs 4 or 8 words per lock and the scan 4 or 8 loads. | to be confirmed by the owner |
| 6 | Multi-core Cortex-M7: are caches enabled, is there any coherency, which memory attributes does the SoC use for shared RAM, is there a global exclusive monitor? All kernel data shared between cores must be uncached, not only the flags. | UNKNOWN |
| 7 | RISC-V: core type, store buffer or not, behaviour of GCC `__atomic_*` without the A extension, interrupt-mask instruction sequence | not compiled, not verified ([M] where stated) |
| 8 | Eisenberg-McGuire and Knuth were encoded from secondary listings (S15, S11); the N - 1 and 2^(N-1) - 1 bounds are my checker's results for N <= 4, matching what I remember of the literature [M], not read in the original papers. de Bruijn's bound is [M]. | secondary |
| 9 | Black-white bakery details and its claimed properties come from secondary slides (S17); not model-checked. Lamport's Three-Bit Algorithm and the bakery were not model-checked either. | unverified |
| 10 | The byte-lane FCFS adaptation (2.6 c) is my own packing; verified for N = 2, 3 only. | N = 4 unverified |
| 11 | Herlihy-Shavit and Raynal were not read as books. Book section numbers (H-S chapter 2: LockOne/LockTwo/Peterson, filter, fairness, bakery, lower bound on locations; Raynal sec. 2.2.2 and pp. 9-11 as cited by S11/S12) are [M] or second-hand. | second-hand |
| 12 | Cortex-M0+ and Cortex-M3/M4/M7 cycle counts for DMB and load/store; the cycle estimate of a native LDREX/STREX update | not looked up ([M]) |
| 13 | Bit-band alias writes being a locked read-modify-write on the bus | [M]; only "not architectural, optional on M3/M4, absent on M0/M0+" was read [V A1]. |
| 14 | Burns & Lynch 1993 journal version: only the 1980 conference paper was read; the 1993 citation is second-hand. | second-hand |
| 15 | OCR sources (S3, S4, S6, S7, S10): symbols such as "!=" and "<=" were sometimes garbled; each algorithm was cross-checked against a second listing (S11, S8, S16) or against its own correctness argument, and then by the model checker. | residual risk small |
| 16 | The cycle and "tick" conversions in 2.4 and 2.11.3 are estimates from a prototype compiled with one compiler version; the core-id function cost is assumed. | estimate |
| 17 | "Cores run in lockstep at the clock level" is the owner's statement; whether the cores of a given SoC really share one clock and a deterministic bus was not checked against any hardware document. The recommendations do not depend on it (the default is correct for every schedule), only the fairness discussion does. | owner's statement |
| 18 | How a core learns its own number on Cortex-M0 or RISC-V (board hook) and what that costs per lock; whether it can be cached per core. | UNKNOWN (board-specific) |
