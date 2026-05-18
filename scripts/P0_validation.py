#!/usr/bin/env python3
"""
P0 — Validazione di correttezza per A065992 (FASE 1, prototipo Python).

Scopo:
  oracolo affidabile che riproduce esattamente i termini noti della
  sequenza, verificando la formula chiusa di S(k).

Sintassi:
  python3 P0_validation.py                # test standard fino a 10^7
  python3 P0_validation.py --extended     # include test fino a 10^8 (~3 min)

Output atteso:
  - validazione di 8 termini per k <= 10^5
  - validazione di 14 termini per k <= 10^7
  - validazione di 14-15 termini per k <= 10^8 (se --extended)
"""

import math
import time
import sys

# Termini noti A065992 (b065992.txt)
KNOWN = [
    6, 12, 31, 40, 411, 1638, 2352, 9465, 263284, 647498,
    1227466, 3179974, 4027111, 5382959, 29444851, 32585267,
    50402546, 52610042, 98185445,
    # 20..23: troppo grandi per Python puro in tempi ragionevoli
    # 3750320631, 14471636075, 79389982446, 157183654414
]

def S(k):
    """Somma dei non-quadrati in [1,k]. Formula chiusa, esatta per ogni k."""
    m = math.isqrt(k)
    return k * (k + 1) // 2 - m * (m + 1) * (2 * m + 1) // 6

def is_square(n):
    """Test di quadrato perfetto su intero non negativo."""
    if n < 0:
        return False
    s = math.isqrt(n)
    return s * s == n

def find_terms_naive(k_max):
    """Convenzione OEIS: k >= 2 (S(1)=0 escluso)."""
    return [k for k in range(2, k_max + 1) if is_square(S(k))]

def find_terms_strip(m_max):
    """Loop strip-sieve su (m,r), specchio della struttura C17."""
    hits = []
    for m in range(1, m_max + 1):
        m_sq = m * m
        S_curr = S(m_sq)  # base della striscia (escluso m^2 stesso)
        for r in range(1, 2 * m + 1):
            k = m_sq + r
            S_curr += k
            if is_square(S_curr):
                hits.append(k)
    return hits

def main():
    print("=" * 70)
    print(" P0 — Validazione di correttezza per A065992")
    print("=" * 70)
    print()

    # ---- Test 1: range piccolo, entrambi i metodi ----
    print("TEST 1 — Range k <= 10^5 (entrambi i metodi)")
    print("-" * 70)
    k_max_1 = 100_000
    
    t0 = time.perf_counter()
    hits_naive = find_terms_naive(k_max_1)
    t_naive = time.perf_counter() - t0
    expected_1 = [k for k in KNOWN if k <= k_max_1]
    ok_naive = (hits_naive == expected_1)
    print(f"  naive: {len(hits_naive)} hit in {t_naive:.3f} s  "
          f"{'OK' if ok_naive else 'FAIL'}")

    m_max_1 = math.isqrt(k_max_1)
    t0 = time.perf_counter()
    hits_strip = find_terms_strip(m_max_1)
    t_strip = time.perf_counter() - t0
    upper_strip = (m_max_1 + 1) ** 2 - 1
    expected_strip = [k for k in KNOWN if k <= upper_strip]
    ok_strip = (hits_strip == expected_strip)
    print(f"  strip: {len(hits_strip)} hit in {t_strip:.3f} s  "
          f"{'OK' if ok_strip else 'FAIL'}")
    print(f"  risultati: {hits_naive}")
    print()

    if not (ok_naive and ok_strip):
        print(">>> FALLIMENTO. Fermarsi.")
        sys.exit(1)

    # ---- Test 2: range medio ----
    print("TEST 2 — Range k <= 10^7")
    print("-" * 70)
    k_max_2 = 10_000_000
    t0 = time.perf_counter()
    hits_2 = find_terms_naive(k_max_2)
    t_2 = time.perf_counter() - t0
    expected_2 = [k for k in KNOWN if k <= k_max_2]
    ok_2 = (hits_2 == expected_2)
    print(f"  {len(hits_2)} hit in {t_2:.2f} s  {'OK' if ok_2 else 'FAIL'}")
    print(f"  throughput Python: {k_max_2 / t_2:.2e} cand/s/core")
    print(f"  risultati: {hits_2}")
    print()

    if not ok_2:
        sys.exit(1)

    # ---- Test 3: range esteso opzionale ----
    if "--extended" in sys.argv:
        print("TEST 3 — Range k <= 10^8 (esteso)")
        print("-" * 70)
        k_max_3 = 100_000_000
        t0 = time.perf_counter()
        hits_3 = find_terms_naive(k_max_3)
        t_3 = time.perf_counter() - t0
        expected_3 = [k for k in KNOWN if k <= k_max_3]
        ok_3 = (hits_3 == expected_3)
        print(f"  {len(hits_3)} hit in {t_3:.2f} s  {'OK' if ok_3 else 'FAIL'}")
        print(f"  throughput Python: {k_max_3 / t_3:.2e} cand/s/core")
        print(f"  risultati: {hits_3}")
        print()

    print("=" * 70)
    print(" VALIDAZIONE COMPLETATA")
    print("=" * 70)
    print("  Formula S(k) = k(k+1)/2 - m(m+1)(2m+1)/6  con m = floor(sqrt(k))")
    print("  e' verificata su tutti i termini noti del range testato.")
    print("  Il loop strip su (m,r) produce gli stessi hit del loop naive.")

if __name__ == "__main__":
    main()
