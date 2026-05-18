\\ ============================================================
\\ check_A065992.gp — PARI/GP utilities for OEIS A065992
\\
\\ A065992: k such that the sum of non-square integers in [1,k]
\\          is a perfect square.
\\
\\ Definition: S(k) = k(k+1)/2 - m(m+1)(2m+1)/6, where m = floor(sqrt(k))
\\             k belongs to A065992 iff S(k) is a perfect square.
\\
\\ Usage:
\\   gp < check_A065992.gp
\\   or from the PARI/GP prompt: \r check_A065992.gp
\\ ============================================================

\\ ------------------------------------------------------------
\\ isA065992(n)
\\ Returns 1 if n is a term of A065992, 0 otherwise.
\\ Equivalent to the OEIS program by M. B. Porter (2010).
\\ ------------------------------------------------------------
isA065992(n) = {
  if (n < 2, return(0));
  my(m = sqrtint(n));
  issquare(n*(n+1)/2 - m*(m+1)*(2*m+1)/6)
}

\\ ------------------------------------------------------------
\\ checkA065992(k)
\\ Verifies a candidate term k and prints a detailed report.
\\ Returns 1 if k is a valid term, 0 otherwise.
\\ ------------------------------------------------------------
checkA065992(k) = {
  my(m = sqrtint(k),
     S = k*(k+1)/2 - m*(m+1)*(2*m+1)/6,
     s = sqrtint(S));
  print("k        = ", k);
  print("m        = floor(sqrt(k)) = ", m);
  print("S(k)     = ", S);
  print("sqrt S   = ", s);
  if (s^2 == S,
    print("Check    = OK — k belongs to A065992");
    return(1),
    print("Check    = FAIL — S(k) is not a perfect square");
    return(0)
  )
}

\\ ------------------------------------------------------------
\\ listA065992(kmax)
\\ Lists all terms of A065992 up to kmax.
\\ Warning: slow for large kmax — use only for small ranges.
\\ ------------------------------------------------------------
listA065992(kmax) = {
  my(count = 0);
  for (k = 2, kmax,
    if (isA065992(k),
      count++;
      my(m = sqrtint(k), S = k*(k+1)/2 - m*(m+1)*(2*m+1)/6);
      printf("a(%d) = %d  [y=%d, S(k)=%d]\n", count, k, sqrtint(S), S)
    )
  );
  printf("Total: %d terms up to %d\n", count, kmax)
}

\\ ------------------------------------------------------------
\\ verifyAll()
\\ Verifies all 28 known terms a(1)..a(28).
\\ All must return OK; any FAIL signals a discrepancy.
\\ ------------------------------------------------------------
verifyAll() = {
  my(terms = [6, 12, 31, 40, 411, 1638, 2352, 9465, 263284, 647498,
              1227466, 3179974, 4027111, 5382959, 29444851, 32585267,
              50402546, 52610042, 98185445, 3750320631, 14471636075,
              79389982446, 157183654414,
              3694426228705, 8033724659186, 15902945574636,
              86370169827941, 168774383167766]);
  my(ok = 1);
  print("Verifying all 28 known terms of A065992...");
  for (i = 1, #terms,
    my(k = terms[i], m = sqrtint(k),
       S = k*(k+1)/2 - m*(m+1)*(2*m+1)/6,
       s = sqrtint(S));
    if (s^2 == S,
      printf("a(%2d) = %d  [y=%d]  OK\n", i, k, s),
      printf("a(%2d) = %d  FAIL\n", i, k);
      ok = 0
    )
  );
  if (ok,
    print("All 28 terms verified successfully."),
    print("WARNING: one or more terms failed verification.")
  );
  ok
}

\\ Run full verification on load
verifyAll()
