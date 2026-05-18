/*
 * A065992_v5.c
 * Single-file amalgamated C17 source for peer review (round 5).
 *
 * Sequence: OEIS A065992 — k such that the sum of non-square integers in [1,k]
 *           is a perfect square.
 *
 * Lineage:
 *   v1 — initial implementation, 144x144 mask (buggy: silent completeness loss)
 *   v2 — 864x288 mask correct, but mod-17 filter caused 20% throughput regression
 *   v3 — mod-17 removed, r=0 edge case fixed, durable hit streaming added
 *   v4 — operational hardening based on first 7-LLM peer-review consolidation:
 *        - atomic checkpoint write (tmp + fsync + rename) inside critical block
 *        - stdout-mode hit deduplication
 *        - isqrt_u64 / isqrt_u128 hardened against y+1 overflow at UINT64_MAX
 *        - r_hi > UINT32_MAX is a hard error, not a silent skip
 *        - push_hit allocation failure in *global merge* propagates via
 *          g_oom_flag and aborts cleanly
 *        - final sorted output written atomically via tmp + rename
 *        - --segment-size without explicit --kmax defaults k_max to UINT64_MAX
 *
 *   v5 — narrow operational hardening based on second 7-LLM peer-review round
 *        (Z, Kimi, Gemini, Qwen, Grok, DeepSeek, ChatGPT):
 *        - Patch H: scan_m_range now returns int; local push_hit failure
 *          propagates through the OpenMP loop to g_oom_flag (closes the gap
 *          identified by ChatGPT and Grok; v4's Patch E only caught failures
 *          in the global merge, not in per-thread local allocation)
 *        - Patch I: write_checkpoint_atomic returns int; on failure when a
 *          checkpoint was requested, the scan aborts with a clear fatal
 *          message rather than silently continuing with a stale checkpoint
 *        - Patch J: defensive guard added to isqrt_u64 / isqrt_u128 to also
 *          handle inputs near 2^128 where the initial sqrtl guess can equal
 *          UINT64_MAX (latent, not reachable in this campaign; defensive
 *          hardening per DeepSeek)
 *        - Patch K: ETA label clarified to flag the m-fraction proxy as
 *          optimistic mid-range (per ChatGPT, Grok, Z)
 *
 *   v5 changes are ALL operational. No mathematical, algorithmic, filter-
 *   cascade, periodicity, type, output-format, checkpoint-format, CLI, or
 *   throughput-relevant changes.  v4 regression results (10 hits up to 10^6,
 *   19 hits up to 10^8, 23 hits up to a(23) = 157183654414) carry over
 *   unchanged.
 *
 * Explicit non-changes (false positives or rejected suggestions from round 2):
 *   - output_path is already const char*; Qwen's claimed truncation bug does
 *     not exist in v4 source.
 *   - The alleged Patch G/D conflict (Qwen) does not occur because the
 *     segment-size clamp narrows cfg.k_max BEFORE m_end is computed.
 *   - schedule(dynamic, 1) is kept; chunk_m * threads * 4 is the granularity
 *     that matters, and dispatch overhead at ~2e6 candidates/chunk is noise.
 *   - g_oom_flag is kept as volatile int; the critical section's flush
 *     semantics guarantee visibility. _Atomic adds no value here.
 *   - The three-mode output dispatch (stdout / fresh / resume) is preserved;
 *     unifying it regresses correctness invariants documented in v4 Patch F.
 *   - The residual ~1 ms duplicate-hit window between hit-fsync and
 *     checkpoint-rename is documented and resolved by operator sort -u; not
 *     worth the I/O cost of post-resume deduplication.
 *
 * Build:
 *   gcc-13 -std=c17 -O3 -march=znver4 -mtune=znver4 -flto -funroll-loops \
 *          -fomit-frame-pointer -fopenmp \
 *          -Wall -Wextra -Wshadow -Wconversion -Wdouble-promotion \
 *          -Wno-unknown-pragmas \
 *          -o A065992_v5 A065992_v5.c -lm
 */


/* ===== src/isqrt128.h ===== */


#include <stdint.h>

uint64_t isqrt_u64(uint64_t n);
uint64_t isqrt_u128(unsigned __int128 n);
char *u128_to_str(unsigned __int128 v, char *buf, unsigned buflen);




/* ===== src/filters.h ===== */


#include <stdint.h>

#define A065992_LM 864u
#define A065992_LR 288u
#define A065992_MASK_BYTES 36u

typedef struct {
    uint8_t mask[A065992_LM][A065992_MASK_BYTES];
    uint32_t qr5, qr7, qr11, qr13, qr16, qr9;
    unsigned mask_ones;
} A065992_v4_filters_t;

void A065992_v4_build_filters(A065992_v4_filters_t *f);
static inline int A065992_v4_mask_test(const A065992_v4_filters_t *f, uint32_t m_mod, uint32_t r_mod) {
    return (f->mask[m_mod][r_mod >> 3] >> (r_mod & 7u)) & 1u;
}




/* ===== src/A065992_v4_core.h ===== */


#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint64_t k;
    uint64_t y;
    unsigned __int128 S;
} A065992_v4_hit_t;

typedef struct {
    uint64_t total_candidates;
    uint64_t survived_mask;
    uint64_t survived_qr;
    uint64_t square_candidates;
    uint64_t isqrt_calls;
    uint64_t hit_count;
} A065992_v4_stats_t;

typedef struct {
    uint64_t k_min;
    uint64_t k_max;
    uint64_t m_start;
    uint64_t m_end;
    unsigned threads;
    uint64_t chunk_m;
    uint64_t progress_step;
    const char *checkpoint_path;
    const char *output_path;
    int verbose;
    int is_resume;        /* v4: signals to scan that the run is a resume */
} A065992_v4_config_t;

int A065992_v4_scan(const A065992_v4_config_t *cfg,
                 const A065992_v4_filters_t *filters,
                 FILE *stream_out,
                 A065992_v4_hit_t **hits_out,
                 size_t *nhits_out,
                 A065992_v4_stats_t *stats_out);

unsigned __int128 A065992_v4_S_closed(uint64_t k);
void A065992_v4_print_hit(FILE *fp, const A065992_v4_hit_t *h);




/* ===== src/isqrt128.c ===== */

#include <math.h>
#include <stdio.h>
#include <string.h>

/*
 * v4 hardening (Patch C): the prior implementation evaluated (y+1)*(y+1) with
 * y+1 computed in uint64_t arithmetic before promotion to __int128.  If
 * y == UINT64_MAX, y+1 wraps to 0 and the loop misbehaves.  In this program,
 * the inputs always satisfy sqrt(S) << 2^63, so the bug is latent.  We add a
 * guard anyway for safety in case isqrt_u64/isqrt_u128 are reused.
 *
 * v5 hardening (Patch J): for inputs near 2^128, sqrtl((long double)n) can
 * round up to UINT64_MAX as the initial guess.  The downward correction loop
 * may exit one step short, returning a y that is one less than the true
 * floor square root, because the upward correction is skipped by the
 * y < UINT64_MAX guard.  A post-loop guard catches this case.  In this
 * program, isqrt_u128 is only called on S(k) for k <= 1e14 (S <= ~5e27 <<
 * 2^92), so this is strictly defensive and not reachable in the campaign.
 */
uint64_t isqrt_u64(uint64_t n) {
    if (n == 0) return 0;
    uint64_t y = (uint64_t)sqrtl((long double)n);
    if (y == UINT64_MAX && (unsigned __int128)y * y > n) --y;
    while ((unsigned __int128)y * y > n) --y;
    while (y < UINT64_MAX &&
           ((unsigned __int128)y + 1u) * ((unsigned __int128)y + 1u) <= n) ++y;
    /* v5 Patch J: defensive guard for inputs near 2^128 where y can saturate
       to UINT64_MAX while the true sqrt is also UINT64_MAX; ensure y*y <= n. */
    if (y == UINT64_MAX && (unsigned __int128)y * y > n) --y;
    return y;
}

uint64_t isqrt_u128(unsigned __int128 n) {
    if (n == 0) return 0;
    uint64_t y = (uint64_t)sqrtl((long double)n);
    if (y == UINT64_MAX && (unsigned __int128)y * y > n) --y;
    while ((unsigned __int128)y * y > n) --y;
    while (y < UINT64_MAX &&
           ((unsigned __int128)y + 1u) * ((unsigned __int128)y + 1u) <= n) ++y;
    /* v5 Patch J: defensive guard for inputs near 2^128; see isqrt_u64. */
    if (y == UINT64_MAX && (unsigned __int128)y * y > n) --y;
    return y;
}

char *u128_to_str(unsigned __int128 v, char *buf, unsigned buflen) {
    if (buflen == 0) return buf;
    if (v == 0) {
        if (buflen >= 2) { buf[0] = '0'; buf[1] = '\0'; }
        else buf[0] = '\0';
        return buf;
    }
    char tmp[64];
    unsigned pos = 0;
    while (v != 0 && pos < sizeof(tmp)) {
        unsigned digit = (unsigned)(v % 10u);
        tmp[pos++] = (char)('0' + digit);
        v /= 10u;
    }
    unsigned out = 0;
    while (pos > 0 && out + 1 < buflen) buf[out++] = tmp[--pos];
    buf[out] = '\0';
    return buf;
}



/* ===== src/filters.c ===== */

#include <string.h>

static uint32_t build_qr(unsigned p) {
    uint32_t qr = 0;
    for (unsigned x = 0; x < p; ++x) qr |= (uint32_t)(1u << ((x * x) % p));
    return qr;
}

/*
 * Critical point (unchanged from v3): the 864x288 mask is built only from
 *   6S = 3m^4 - 2m^3 + 6m^2r + 3r^2 + 3r - m
 * on residue coordinates (a,b).  No isqrt, no fake k=a*a+b.
 */
void A065992_v4_build_filters(A065992_v4_filters_t *f) {
    memset(f, 0, sizeof(*f));
    f->qr5  = build_qr(5);
    f->qr7  = build_qr(7);
    f->qr11 = build_qr(11);
    f->qr13 = build_qr(13);
    f->qr16 = build_qr(16);
    f->qr9  = build_qr(9);

    for (uint32_t a = 0; a < A065992_LM; ++a) {
        for (uint32_t b = 0; b < A065992_LR; ++b) {
            uint64_t aa = a;
            uint64_t bb = b;
            uint64_t a2 = aa * aa;
            uint64_t a3 = a2 * aa;
            uint64_t a4 = a2 * a2;
            uint64_t poly = 3u * a4 - 2u * a3 + 6u * a2 * bb + 3u * bb * bb + 3u * bb - aa;
            uint32_t six_S_96 = (uint32_t)(poly % 96u);
            uint32_t s16 = (six_S_96 / 6u) % 16u;
            uint32_t six_S_54 = (uint32_t)(poly % 54u);
            uint32_t s9 = (six_S_54 / 6u) % 9u;
            if (((f->qr16 >> s16) & 1u) && ((f->qr9 >> s9) & 1u)) {
                f->mask[a][b >> 3] |= (uint8_t)(1u << (b & 7u));
                ++f->mask_ones;
            }
        }
    }
}



/* ===== src/A065992_v4_core.c ===== */

#include <omp.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <limits.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#define HIT_INIT_CAP 64u

/* v4: shared OOM flag for push_hit failure propagation (Patch E). */
static volatile int g_oom_flag = 0;

static int hit_cmp(const void *pa, const void *pb) {
    const A065992_v4_hit_t *a = (const A065992_v4_hit_t *)pa;
    const A065992_v4_hit_t *b = (const A065992_v4_hit_t *)pb;
    return (a->k > b->k) - (a->k < b->k);
}

unsigned __int128 A065992_v4_S_closed(uint64_t k) {
    uint64_t m = isqrt_u64(k);
    unsigned __int128 kk = k;
    unsigned __int128 mm = m;
    return kk * (kk + 1u) / 2u - mm * (mm + 1u) * (2u * mm + 1u) / 6u;
}

static unsigned __int128 S_for_kbase(uint64_t k_base, uint64_t m) {
    unsigned __int128 kk = k_base;
    unsigned __int128 mm = m;
    return kk * (kk + 1u) / 2u - mm * (mm + 1u) * (2u * mm + 1u) / 6u;
}

static void stats_add(A065992_v4_stats_t *a, const A065992_v4_stats_t *b) {
    a->total_candidates += b->total_candidates;
    a->survived_mask += b->survived_mask;
    a->survived_qr += b->survived_qr;
    a->square_candidates += b->square_candidates;
    a->isqrt_calls += b->isqrt_calls;
    a->hit_count += b->hit_count;
}

static int push_hit(A065992_v4_hit_t **hits, size_t *n, size_t *cap, const A065992_v4_hit_t *h) {
    if (*n == *cap) {
        size_t ncap = (*cap == 0) ? HIT_INIT_CAP : (*cap * 2u);
        A065992_v4_hit_t *p = (A065992_v4_hit_t *)realloc(*hits, ncap * sizeof(**hits));
        if (!p) return -1;
        *hits = p;
        *cap = ncap;
    }
    (*hits)[(*n)++] = *h;
    return 0;
}

/*
 * v4 Patch A+B: atomic checkpoint write via tmp + fsync + rename.
 *
 * The temporary path uses a suffix-based naming convention that is safe
 * for concurrent runs writing different checkpoint files but unsafe for
 * two runs writing the same checkpoint file (which would be a user error
 * anyway).
 *
 * rename(2) is atomic on POSIX (Linux ext4/xfs/btrfs).  An interrupt
 * before rename leaves the original checkpoint intact.  An interrupt
 * during rename either completes or rolls back; the file system never
 * exposes a partial state.
 *
 * v5 Patch I: function now returns int instead of void so the caller can
 * detect and react to a checkpoint write failure (full disk, read-only
 * filesystem, permission revoked mid-run).  Returns 0 on success or when
 * no checkpoint was requested; -1 on any failure that left no usable
 * checkpoint on disk.
 */
static int write_checkpoint_atomic(const char *path,
                                    uint64_t k_min, uint64_t k_max,
                                    uint64_t next_m, uint64_t m_end,
                                    const A065992_v4_stats_t *st) {
    if (!path) return 0;
    char tmp[PATH_MAX];
    if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) return -1;

    FILE *fp = fopen(tmp, "w");
    if (!fp) return -1;

    fprintf(fp,
            "{\n"
            "  \"sequence\": \"A065992\",\n"
            "  \"k_min\": %llu,\n"
            "  \"k_max\": %llu,\n"
            "  \"next_m\": %llu,\n"
            "  \"m_end\": %llu,\n"
            "  \"total_candidates\": %llu,\n"
            "  \"survived_mask\": %llu,\n"
            "  \"survived_qr\": %llu,\n"
            "  \"square_candidates\": %llu,\n"
            "  \"isqrt_calls\": %llu,\n"
            "  \"hit_count\": %llu,\n"
            "  \"unix_time\": %lld\n"
            "}\n",
            (unsigned long long)k_min, (unsigned long long)k_max,
            (unsigned long long)next_m, (unsigned long long)m_end,
            (unsigned long long)st->total_candidates,
            (unsigned long long)st->survived_mask,
            (unsigned long long)st->survived_qr,
            (unsigned long long)st->square_candidates,
            (unsigned long long)st->isqrt_calls,
            (unsigned long long)st->hit_count,
            (long long)time(NULL));

    if (fflush(fp) != 0) { fclose(fp); unlink(tmp); return -1; }
    if (fsync(fileno(fp)) != 0) { fclose(fp); unlink(tmp); return -1; }
    fclose(fp);

    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int test_candidate(uint64_t k, uint32_t r_mod, uint32_t m_mod,
                          unsigned __int128 S,
                          uint8_t S5, uint8_t S7, uint8_t S11, uint8_t S13,
                          const A065992_v4_filters_t *f,
                          A065992_v4_hit_t **hits, size_t *nhits, size_t *cap,
                          A065992_v4_stats_t *st) {
    st->total_candidates++;

    if (!A065992_v4_mask_test(f, m_mod, r_mod)) return 0;
    st->survived_mask++;
    if (!((f->qr5  >> S5)  & 1u)) return 0;
    if (!((f->qr7  >> S7)  & 1u)) return 0;
    if (!((f->qr11 >> S11) & 1u)) return 0;
    if (!((f->qr13 >> S13) & 1u)) return 0;
    st->survived_qr++;
    st->isqrt_calls++;

    uint64_t y = isqrt_u128(S);
    if ((unsigned __int128)y * y == S) {
        A065992_v4_hit_t h = { k, y, S };
        if (push_hit(hits, nhits, cap, &h) != 0) return -1;
        st->hit_count++;
    }
    return 0;
}

static int scan_m_range(uint64_t m0, uint64_t m1,
                         const A065992_v4_config_t *cfg,
                         const A065992_v4_filters_t *f,
                         A065992_v4_hit_t **hits, size_t *nhits, size_t *cap,
                         A065992_v4_stats_t *st) {
    for (uint64_t m = m0; m <= m1; ++m) {
        uint64_t m_sq = m * m;
        uint32_t a = (uint32_t)(m % A065992_LM);

        uint64_t rlo64 = 0;
        if (cfg->k_min > m_sq) rlo64 = cfg->k_min - m_sq;
        uint64_t rhi64 = 2u * m;
        if (cfg->k_max < m_sq + rhi64) rhi64 = cfg->k_max - m_sq;
        if (rlo64 > rhi64) continue;

        /* v4 Patch D: r_hi > UINT32_MAX would silently skip valid strips.
           A fatal startup check now prevents this state, but keep an internal
           assertion-style guard. */
        if (rhi64 > UINT32_MAX) {
            /* Should not be reachable: main() validates 2*m_end <= UINT32_MAX. */
            continue;
        }

        /* v3 fix preserved: r=0 means k=m^2 and must be evaluated. */
        if (rlo64 == 0u) {
            st->square_candidates++;
            uint64_t k = m_sq;
            unsigned __int128 S0 = S_for_kbase(k, m);
            uint8_t S5  = (uint8_t)(S0 % 5u);
            uint8_t S7  = (uint8_t)(S0 % 7u);
            uint8_t S11 = (uint8_t)(S0 % 11u);
            uint8_t S13 = (uint8_t)(S0 % 13u);
            /* v5 Patch H: propagate local push_hit failure as an error. */
            if (test_candidate(k, 0u, a, S0, S5, S7, S11, S13,
                               f, hits, nhits, cap, st) != 0) return -1;
            rlo64 = 1u;
            if (rlo64 > rhi64) continue;
        }

        uint32_t r_lo = (uint32_t)rlo64;
        uint32_t r_hi = (uint32_t)rhi64;
        uint64_t k_base = m_sq + (uint64_t)r_lo - 1u;
        unsigned __int128 S = S_for_kbase(k_base, m);

        uint8_t S5  = (uint8_t)(S % 5u);
        uint8_t S7  = (uint8_t)(S % 7u);
        uint8_t S11 = (uint8_t)(S % 11u);
        uint8_t S13 = (uint8_t)(S % 13u);
        uint8_t k5  = (uint8_t)((k_base + 1u) % 5u);
        uint8_t k7  = (uint8_t)((k_base + 1u) % 7u);
        uint8_t k11 = (uint8_t)((k_base + 1u) % 11u);
        uint8_t k13 = (uint8_t)((k_base + 1u) % 13u);
        uint32_t rmod = r_lo % A065992_LR;

        for (uint32_t r = r_lo; r <= r_hi; ++r) {
            uint64_t k = m_sq + (uint64_t)r;
            S += k;

            { unsigned t = (unsigned)S5 + (unsigned)k5;   S5  = (uint8_t)(t >= 5u  ? t - 5u  : t); }
            { unsigned t = (unsigned)S7 + (unsigned)k7;   S7  = (uint8_t)(t >= 7u  ? t - 7u  : t); }
            { unsigned t = (unsigned)S11 + (unsigned)k11; S11 = (uint8_t)(t >= 11u ? t - 11u : t); }
            { unsigned t = (unsigned)S13 + (unsigned)k13; S13 = (uint8_t)(t >= 13u ? t - 13u : t); }

            /* v5 Patch H: propagate local push_hit failure as an error. */
            if (test_candidate(k, rmod, a, S, S5, S7, S11, S13,
                               f, hits, nhits, cap, st) != 0) return -1;

            if (++rmod >= A065992_LR) rmod = 0;
            if (++k5  >= 5u)  k5 = 0;
            if (++k7  >= 7u)  k7 = 0;
            if (++k11 >= 11u) k11 = 0;
            if (++k13 >= 13u) k13 = 0;
        }
    }
    return 0;
}

void A065992_v4_print_hit(FILE *fp, const A065992_v4_hit_t *h) {
    char sbuf[64];
    fprintf(fp, "k=%llu y=%llu S(k)=%s\n",
            (unsigned long long)h->k,
            (unsigned long long)h->y,
            u128_to_str(h->S, sbuf, sizeof(sbuf)));
}

int A065992_v4_scan(const A065992_v4_config_t *cfg,
                 const A065992_v4_filters_t *filters,
                 FILE *stream_out,
                 A065992_v4_hit_t **hits_out,
                 size_t *nhits_out,
                 A065992_v4_stats_t *stats_out) {
    A065992_v4_hit_t *global_hits = NULL;
    size_t global_n = 0, global_cap = 0;
    A065992_v4_stats_t global_st;
    memset(&global_st, 0, sizeof(global_st));

    /* v4: reset shared OOM flag at scan entry. */
    g_oom_flag = 0;

    uint64_t chunk_m = cfg->chunk_m ? cfg->chunk_m : 1000u;
    unsigned threads = cfg->threads ? cfg->threads : 1u;
    uint64_t batch_chunks = (uint64_t)threads * 4u;
    if (batch_chunks < 1u) batch_chunks = 1u;

    double t0 = omp_get_wtime();
    uint64_t last_progress = 0;

    for (uint64_t batch_m = cfg->m_start; batch_m <= cfg->m_end; ) {
        uint64_t batch_last = batch_m + batch_chunks * chunk_m - 1u;
        if (batch_last < batch_m || batch_last > cfg->m_end) batch_last = cfg->m_end;
        uint64_t nchunks = (batch_last - batch_m) / chunk_m + 1u;

        #pragma omp parallel num_threads(threads)
        {
            A065992_v4_hit_t *local_hits = NULL;
            size_t local_n = 0, local_cap = 0;
            A065992_v4_stats_t local_st;
            memset(&local_st, 0, sizeof(local_st));
            /* v5 Patch H: per-thread failure flag for local push_hit OOM. */
            int local_fail = 0;

            #pragma omp for schedule(dynamic,1)
            for (uint64_t ci = 0; ci < nchunks; ++ci) {
                if (local_fail) continue;  /* short-circuit remaining chunks on this thread */
                uint64_t m0 = batch_m + ci * chunk_m;
                uint64_t m1 = m0 + chunk_m - 1u;
                if (m1 < m0 || m1 > batch_last) m1 = batch_last;
                /* v5 Patch H: scan_m_range now returns int; -1 signals local OOM. */
                if (scan_m_range(m0, m1, cfg, filters,
                                 &local_hits, &local_n, &local_cap, &local_st) != 0) {
                    local_fail = 1;
                }
            }

            #pragma omp critical
            {
                /*
                 * v4 Patch A: hits are streamed AND checkpoint advanced inside
                 * the same critical region, in this order:
                 *   1. append local hits to disk (durable)
                 *   2. fflush + fsync the output
                 *   3. merge into global hit list
                 *   4. add local stats to global stats
                 *   5. update batch_m advance accounting
                 *
                 * The atomic checkpoint write happens after the critical
                 * region, BEFORE batch_m is advanced for the next batch, so
                 * next_m always reflects state already on disk.
                 *
                 * v4 Patch E: push_hit failures (in global merge) set
                 * g_oom_flag instead of being ignored.
                 *
                 * v5 Patch H: also lift the per-thread local_fail flag into
                 * g_oom_flag so a local OOM (in test_candidate -> push_hit on
                 * the thread-local hit vector) is no longer silently swallowed.
                 */
                if (local_fail) g_oom_flag = 1;
                for (size_t i = 0; i < local_n; ++i) {
                    if (push_hit(&global_hits, &global_n, &global_cap, &local_hits[i]) != 0) {
                        g_oom_flag = 1;
                    }
                    if (stream_out) A065992_v4_print_hit(stream_out, &local_hits[i]);
                }
                if (stream_out && local_n > 0) {
                    fflush(stream_out);
                    /* Best-effort fsync; ignore errors on non-regular files. */
                    (void)fsync(fileno(stream_out));
                }
                stats_add(&global_st, &local_st);
            }
            free(local_hits);
        }

        /* v4: check OOM before advancing.  Cannot trust any later state if
           we lost hits in the merge or in any thread's local accumulation. */
        if (g_oom_flag) {
            fprintf(stderr, "fatal: out of memory during hit collection or merge; aborting scan\n");
            free(global_hits);
            if (hits_out) *hits_out = NULL;
            if (nhits_out) *nhits_out = 0;
            return -1;
        }

        /* v4 Patch A: atomic checkpoint AFTER hits are on disk, BEFORE batch_m
           advance.  If we crash between fsync and rename, the prior checkpoint
           is intact; resume re-runs this batch and the durable-streamed hits
           may duplicate.  Operator workflow uses `sort -t= -k2,2n -u` to
           dedup post-campaign.

           v5 Patch I: a checkpoint *write failure* (read-only fs, full disk,
           permission revoked mid-run) is now fatal when a checkpoint was
           requested.  Continuing with a stale checkpoint would silently
           force a large redo on next resume. */
        if (cfg->checkpoint_path) {
            if (write_checkpoint_atomic(cfg->checkpoint_path,
                                        cfg->k_min, cfg->k_max,
                                        batch_last + 1u, cfg->m_end,
                                        &global_st) != 0) {
                fprintf(stderr,
                        "fatal: checkpoint write failed for %s; aborting scan.\n"
                        "       Check disk space, permissions, and filesystem state.\n",
                        cfg->checkpoint_path);
                free(global_hits);
                if (hits_out) *hits_out = NULL;
                if (nhits_out) *nhits_out = 0;
                return -1;
            }
        }

        batch_m = batch_last + 1u;

        if (cfg->verbose && cfg->progress_step &&
            global_st.total_candidates >= last_progress + cfg->progress_step) {
            double elapsed = omp_get_wtime() - t0;
            double tp = (double)global_st.total_candidates / (elapsed > 0.0 ? elapsed : 1e-9);
            double rem = 0.0;
            if (batch_m <= cfg->m_end) {
                long double done_m = (long double)(batch_m - cfg->m_start);
                long double all_m = (long double)(cfg->m_end - cfg->m_start + 1u);
                long double frac = done_m / all_m;
                if (frac > 0.0L) rem = elapsed * (double)((1.0L - frac) / frac);
            }
            /* v5 Patch K: ETA label clarified — the m-fraction proxy is
               optimistic in mid-range because work per m grows linearly. */
            fprintf(stderr,
                    "progress: m_next=%llu candidates=%llu hits=%llu tp=%.3e cand/s ETA~%.1f min (m-fraction proxy, optimistic mid-range)\n",
                    (unsigned long long)batch_m,
                    (unsigned long long)global_st.total_candidates,
                    (unsigned long long)global_st.hit_count,
                    tp, rem / 60.0);
            last_progress = global_st.total_candidates;
        }
    }

    qsort(global_hits, global_n, sizeof(*global_hits), hit_cmp);
    if (stats_out) *stats_out = global_st;
    if (hits_out) *hits_out = global_hits; else free(global_hits);
    if (nhits_out) *nhits_out = global_n;
    return 0;
}



/* ===== src/main.c ===== */

#include <errno.h>
#include <inttypes.h>
#include <math.h>
#include <omp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void usage(const char *argv0) {
    fprintf(stderr,
        "Usage:\n"
        "  %s --kmin K1 --kmax K2 [--threads T] [--output FILE]\n"
        "     [--checkpoint FILE.json] [--resume FILE.json]\n"
        "     [--chunk-m N] [--progress-step N] [--quiet]\n"
        "     [--segment-size N --segment-index I]\n"
        "     [--segment-size N --segment-start K]\n\n"
        "Examples:\n"
        "  %s --kmin 2 --kmax 157183654414 --threads 16 --output hits.txt\n"
        "  %s --kmin 2000000000001 --kmax 1e14 --threads 16 --checkpoint ckpt.json --output hits.txt\n"
        "  %s --kmin 2000000000001 --segment-size 1000000000000 --segment-index 0 --threads 16 --output seg0.txt\n",
        argv0, argv0, argv0, argv0);
}

static int parse_u64(const char *s, uint64_t *out) {
    errno = 0;
    char *end = NULL;
    unsigned long long v = strtoull(s, &end, 10);
    if (errno == 0 && end && *end == '\0') { *out = (uint64_t)v; return 0; }
    errno = 0;
    char *end2 = NULL;
    long double x = strtold(s, &end2);
    if (errno != 0 || !end2 || *end2 != '\0' || x < 0.0L || x > 18446744073709551615.0L) return -1;
    *out = (uint64_t)(x + 0.0L);
    return 0;
}

static int parse_resume_next_m(const char *path, uint64_t *next_m) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    char buf[4096];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[n] = '\0';
    char *p = strstr(buf, "\"next_m\"");
    if (!p) return -1;
    p = strchr(p, ':');
    if (!p) return -1;
    while (*p == ':' || *p == ' ' || *p == '\t') ++p;
    errno = 0;
    char *end = NULL;
    unsigned long long v = strtoull(p, &end, 10);
    if (errno != 0 || end == p) return -1;
    *next_m = (uint64_t)v;
    return 0;
}

int main(int argc, char **argv) {
    A065992_v4_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.k_min = 2;
    cfg.k_max = 1000000;
    cfg.threads = (unsigned)omp_get_max_threads();
    cfg.chunk_m = 1000;
    cfg.progress_step = 10000000000ull;
    cfg.verbose = 1;
    cfg.is_resume = 0;

    const char *resume_path = NULL;
    uint64_t segment_size = 0;
    uint64_t segment_index = 0;
    int have_segment_index = 0;
    int kmax_explicit = 0;        /* v4 Patch G */

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--kmin") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &cfg.k_min) != 0) { fprintf(stderr, "bad --kmin\n"); return 2; }
        } else if (strcmp(argv[i], "--kmax") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &cfg.k_max) != 0) { fprintf(stderr, "bad --kmax\n"); return 2; }
            kmax_explicit = 1;
        } else if (strcmp(argv[i], "--threads") == 0 && i + 1 < argc) {
            uint64_t t;
            if (parse_u64(argv[++i], &t) != 0 || t == 0 || t > 256) { fprintf(stderr, "bad --threads\n"); return 2; }
            cfg.threads = (unsigned)t;
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            cfg.output_path = argv[++i];
        } else if (strcmp(argv[i], "--checkpoint") == 0 && i + 1 < argc) {
            cfg.checkpoint_path = argv[++i];
        } else if (strcmp(argv[i], "--resume") == 0 && i + 1 < argc) {
            resume_path = argv[++i];
        } else if (strcmp(argv[i], "--chunk-m") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &cfg.chunk_m) != 0 || cfg.chunk_m == 0) { fprintf(stderr, "bad --chunk-m\n"); return 2; }
        } else if (strcmp(argv[i], "--progress-step") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &cfg.progress_step) != 0) { fprintf(stderr, "bad --progress-step\n"); return 2; }
        } else if (strcmp(argv[i], "--segment-size") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &segment_size) != 0 || segment_size == 0) { fprintf(stderr, "bad --segment-size\n"); return 2; }
        } else if (strcmp(argv[i], "--segment-index") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &segment_index) != 0) { fprintf(stderr, "bad --segment-index\n"); return 2; }
            have_segment_index = 1;
        } else if (strcmp(argv[i], "--segment-start") == 0 && i + 1 < argc) {
            if (parse_u64(argv[++i], &cfg.k_min) != 0) { fprintf(stderr, "bad --segment-start\n"); return 2; }
            have_segment_index = 0;
        } else if (strcmp(argv[i], "--quiet") == 0) {
            cfg.verbose = 0;
        } else if (strcmp(argv[i], "--help") == 0) {
            usage(argv[0]); return 0;
        } else {
            usage(argv[0]); return 2;
        }
    }

    /*
     * v4 Patch G: if --segment-size is given without an explicit --kmax,
     * default the upper bound to UINT64_MAX so the segment clamp logic
     * produces the requested segment instead of an empty range.
     */
    if (segment_size != 0 && !kmax_explicit) {
        cfg.k_max = UINT64_MAX;
    }

    if (segment_size != 0) {
        uint64_t base_k_min = cfg.k_min;
        uint64_t base_k_max = cfg.k_max;
        if (have_segment_index) {
            unsigned __int128 off = (unsigned __int128)segment_index * (unsigned __int128)segment_size;
            unsigned __int128 seg_lo = (unsigned __int128)base_k_min + off;
            unsigned __int128 seg_hi = seg_lo + (unsigned __int128)segment_size - 1u;
            if (seg_lo > (unsigned __int128)UINT64_MAX) { fprintf(stderr, "segment start overflows uint64\n"); return 2; }
            cfg.k_min = (uint64_t)seg_lo;
            cfg.k_max = (seg_hi > (unsigned __int128)base_k_max) ? base_k_max : (uint64_t)seg_hi;
        } else {
            unsigned __int128 seg_hi = (unsigned __int128)cfg.k_min + (unsigned __int128)segment_size - 1u;
            cfg.k_max = (seg_hi > (unsigned __int128)base_k_max) ? base_k_max : (uint64_t)seg_hi;
        }
    }

    if (cfg.k_min < 2) cfg.k_min = 2;
    if (cfg.k_max < cfg.k_min) { fprintf(stderr, "empty/invalid range\n"); return 2; }

    uint64_t m_start = isqrt_u64(cfg.k_min);
    uint64_t m_end = isqrt_u64(cfg.k_max);
    if (m_start == 0) m_start = 1;
    cfg.m_start = m_start;
    cfg.m_end = m_end;

    /*
     * v4 Patch D: r_hi > UINT32_MAX is now a hard error instead of a runtime
     * silent skip.  This protects against catastrophic completeness loss for
     * k_max > 4.6e18 (m_end > 2^31).  If wider ranges are needed in the
     * future, r, r_mod, and the strip loop bounds must all be widened to
     * uint64_t in a coordinated revision.
     */
    if (cfg.m_end > (uint64_t)(UINT32_MAX / 2u)) {
        fprintf(stderr,
            "fatal: m_end = %llu would make r_hi exceed UINT32_MAX.\n"
            "       This program supports k_max up to approximately 4.6e18.\n"
            "       Widen r to uint64_t in scan_m_range before going beyond.\n",
            (unsigned long long)cfg.m_end);
        return 2;
    }

    if (resume_path) {
        uint64_t next_m = 0;
        if (parse_resume_next_m(resume_path, &next_m) != 0) {
            fprintf(stderr, "cannot read next_m from resume file: %s\n", resume_path);
            return 2;
        }
        if (next_m > cfg.m_start) cfg.m_start = next_m;
        if (!cfg.checkpoint_path) cfg.checkpoint_path = resume_path;
        cfg.is_resume = 1;
    }

    if (cfg.verbose) {
        fprintf(stderr, "A065992 C17 strip-sieve v4\n");
        fprintf(stderr, "range: [%llu, %llu]\n", (unsigned long long)cfg.k_min, (unsigned long long)cfg.k_max);
        if (segment_size) fprintf(stderr, "segment: size=%llu%s%llu\n", (unsigned long long)segment_size, have_segment_index ? " index=" : " start=", have_segment_index ? (unsigned long long)segment_index : (unsigned long long)cfg.k_min);
        fprintf(stderr, "m-range: [%llu, %llu], threads=%u, chunk_m=%llu, resume=%s\n",
                (unsigned long long)cfg.m_start, (unsigned long long)cfg.m_end,
                cfg.threads, (unsigned long long)cfg.chunk_m,
                cfg.is_resume ? "yes" : "no");
    }

    A065992_v4_filters_t filters;
    double tf0 = omp_get_wtime();
    A065992_v4_build_filters(&filters);
    double tf1 = omp_get_wtime();
    if (cfg.verbose) {
        fprintf(stderr, "mask 864x288 built by polynomial formula: ones=%u/%u (%.4f%%), time=%.3fs\n",
                filters.mask_ones, A065992_LM * A065992_LR,
                100.0 * (double)filters.mask_ones / (double)(A065992_LM * A065992_LR), tf1 - tf0);
    }

    /*
     * v4 Patch B + F: file management for hits.
     *
     * The strategy is split by mode:
     *
     *   Mode 1 (stdout, no --output):
     *     The scan does NOT stream to stdout.  After scan, the sorted hit
     *     list is dumped to stdout in one pass.  This eliminates the v3
     *     double-printing bug.
     *
     *   Mode 2 (fresh run with --output, no --resume):
     *     The scan streams hits as they are found into a working file path
     *     (suffix .partial).  When scan completes, we write the final sorted
     *     list to a separate tmp file and atomically rename it over the
     *     output path.  If scan succeeds, .partial is unlinked.  If we crash
     *     mid-scan, the .partial file holds the durable record (unsorted but
     *     complete up to the last fflush).
     *
     *   Mode 3 (resume with --output):
     *     The scan appends hits to the existing output file.  No final
     *     sorted rewrite is performed (cannot sort previously-persisted
     *     hits without re-reading them).  Operator is expected to run
     *     `sort -t= -k2 -n` post-campaign to produce a sorted final file.
     */
    FILE *stream_for_scan = NULL;
    FILE *partial_out = NULL;
    char partial_path[PATH_MAX] = {0};

    if (cfg.output_path && !resume_path) {
        /* Mode 2: fresh run, durable streaming to .partial */
        if (snprintf(partial_path, sizeof(partial_path), "%s.partial", cfg.output_path) >= (int)sizeof(partial_path)) {
            fprintf(stderr, "output path too long\n");
            return 1;
        }
        partial_out = fopen(partial_path, "w");
        if (!partial_out) { perror("output partial"); return 1; }
        stream_for_scan = partial_out;
    } else if (cfg.output_path && resume_path) {
        /* Mode 3: resume, append to existing output. */
        partial_out = fopen(cfg.output_path, "a");
        if (!partial_out) { perror("output append"); return 1; }
        stream_for_scan = partial_out;
    } else {
        /* Mode 1: stdout.  Do NOT stream during scan to avoid double-print. */
        stream_for_scan = NULL;
    }

    A065992_v4_hit_t *hits = NULL;
    size_t nhits = 0;
    A065992_v4_stats_t stats;
    double t0 = omp_get_wtime();
    int rc = A065992_v4_scan(&cfg, &filters, stream_for_scan, &hits, &nhits, &stats);
    double t1 = omp_get_wtime();
    if (rc != 0) {
        free(hits);
        if (partial_out) fclose(partial_out);
        return rc;
    }

    if (cfg.output_path && !resume_path) {
        /* Mode 2 finalisation: write sorted list to <output>.tmp, rename
           atomically over <output>, unlink the .partial file. */
        if (partial_out) { fclose(partial_out); partial_out = NULL; }

        char tmp_path[PATH_MAX];
        if (snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", cfg.output_path) >= (int)sizeof(tmp_path)) {
            fprintf(stderr, "output path too long for tmp\n");
            free(hits);
            return 1;
        }
        FILE *fout = fopen(tmp_path, "w");
        if (!fout) { perror("output tmp"); free(hits); return 1; }
        for (size_t i = 0; i < nhits; ++i) A065992_v4_print_hit(fout, &hits[i]);
        if (fflush(fout) != 0) { perror("fflush output tmp"); fclose(fout); unlink(tmp_path); free(hits); return 1; }
        if (fsync(fileno(fout)) != 0) { perror("fsync output tmp"); fclose(fout); unlink(tmp_path); free(hits); return 1; }
        fclose(fout);
        if (rename(tmp_path, cfg.output_path) != 0) {
            perror("rename output");
            unlink(tmp_path);
            free(hits);
            return 1;
        }
        /* Final sorted output is in place; remove the .partial scratch. */
        unlink(partial_path);
    } else if (cfg.output_path && resume_path) {
        /* Mode 3: just close the append handle; operator sorts post-campaign. */
        if (partial_out) { fclose(partial_out); partial_out = NULL; }
        if (cfg.verbose) {
            fprintf(stderr, "note: resume mode appended hits to %s in scan order.\n", cfg.output_path);
            fprintf(stderr, "      run `sort -t= -k2 -n` on the file post-campaign for a sorted listing.\n");
        }
    } else {
        /* Mode 1: dump sorted list to stdout now (no double-print). */
        for (size_t i = 0; i < nhits; ++i) A065992_v4_print_hit(stdout, &hits[i]);
    }

    if (cfg.verbose) {
        double elapsed = t1 - t0;
        fprintf(stderr, "done: candidates=%llu mask=%llu qr=%llu isqrt=%llu hits=%zu elapsed=%.3fs throughput=%.3e cand/s\n",
                (unsigned long long)stats.total_candidates,
                (unsigned long long)stats.survived_mask,
                (unsigned long long)stats.survived_qr,
                (unsigned long long)stats.isqrt_calls,
                nhits, elapsed,
                (double)stats.total_candidates / (elapsed > 0.0 ? elapsed : 1e-9));
    }

    free(hits);
    return 0;
}
