# CAMPAIGN METADATA — OEIS A065992
# Computational search for new terms: a(24)–a(28)
# Date: 2026-05-13

---

## Hardware

| Parameter | Value |
|---|---|
| Machine | MinisForum UM790 Pro |
| CPU | AMD Ryzen 9 7940HS (Zen 4, 8C/16T, boost 5.0 GHz) |
| RAM | 64 GB DDR5 |
| OS | Linux Mint 22.3 (kernel 6.x) |
| Compiler | gcc-13 (GCC 13.x) |

## Build flags

```
gcc-13 -std=c17 -O3 -march=znver4 -mtune=znver4 -flto
       -funroll-loops -fomit-frame-pointer -fopenmp
       -Wall -Wextra -Wshadow -Wconversion -Wdouble-promotion
       -Wno-unknown-pragmas -lm
```

## Source

| Item | Value |
|---|---|
| Source file | `A065992_v5.c` (single-file C17 amalgamation) |
| Algorithm | Strip-sieve with 864×288 modular mask + QR filters mod {5,7,11,13} |
| Parallelism | OpenMP, `schedule(dynamic,1)`, `--chunk-m 10` |
| Checkpoint | Atomic JSON checkpoint (`tmp + fsync + rename`) |

## Empirical throughput (measured 2026-05-13)

| Threads | chunk-m | Throughput |
|---|---|---|
| 1 | 10 | 268 × 10⁶ c/s |
| 16 | 1000 (default) | 915 × 10⁶ c/s (poor OpenMP balance at m ≈ 1.4×10⁶) |
| 16 | 10 | **2.05 × 10⁹ c/s** (operational setting) |

Note: default `chunk_m=1000` is adequate for validation ranges (k ≤ 10⁸)
but insufficient to balance 16 threads at m ≈ 1.4×10⁶ where each strip
spans ~2.8×10⁶ candidates. Setting `--chunk-m 10` restores near-linear scaling.

## Campaign 1 — [2×10¹², 10¹⁴]

| Parameter | Value |
|---|---|
| k_min | 2,000,000,000,001 |
| k_max | 100,000,000,000,000 |
| Segments | 14 × ~7.2×10¹² candidates (~1 h each) |
| Total candidates | ~9.8×10¹³ |
| Wall-clock | ~14 h |
| Date | 2026-05-13 |
| New terms found | **4** |

| n | a(n) | y = √S(k) | S(k) |
|---|---|---|---|
| 24 | 3,694,426,228,705 | 2,612,353,385,870 | 6,824,390,212,666,453,115,656,900 |
| 25 | 8,033,724,659,186 | 5,680,700,516,626 | 32,270,358,359,594,903,302,423,876 |
| 26 | 15,902,945,574,636 | 11,245,079,716,721 | 126,451,817,835,410,045,606,991,841 |
| 27 | 86,370,169,827,941 | 61,072,930,587,059 | 3,729,902,850,491,726,770,378,269,481 |

## Campaign 2 — [10¹⁴, 2×10¹⁴]

| Parameter | Value |
|---|---|
| k_min | 100,000,000,000,001 |
| k_max | 200,000,000,000,000 |
| Segments | 14 × ~7.2×10¹² candidates (~1 h each) |
| Total candidates | ~10¹⁴ |
| Wall-clock | ~14 h |
| Date | 2026-05-13 |
| New terms found | **1** |

| n | a(n) | y = √S(k) | S(k) |
|---|---|---|---|
| 28 | 168,774,383,167,766 | 119,341,507,766,421 | 14,242,395,475,962,723,860,295,149,241 |

## Verification

All five new terms independently verified with PARI/GP using:

```pari
checkA065992(k) = {
  my(m = sqrtint(k),
     S = k*(k+1)/2 - m*(m+1)*(2*m+1)/6,
     s = sqrtint(S));
  print("k = ", k, "  S(k) = ", S, "  sqrt = ", s);
  if (s^2 == S, print("OK"), print("FAIL"))
}
```

All returned `issquare(S) = 1`.

## Prior bound

The previous computational search (Johnson, year unknown) established
that no term exists in (a(23), 2×10¹²). Our search extends this to
2×10¹⁴, finding five new terms.

## Search bound summary

| Bound | Source |
|---|---|
| a(23) = 157,183,654,414 | Prior literature |
| No term in (a(23), 2×10¹²) | Johnson (prior bound) |
| Search complete to **2×10¹⁴** | This work (2026) |
