#!/usr/bin/env bash
# =============================================================================
# run_validation.sh — A065992_v5 regression suite (T1–T9) + throughput probe
#
# Usage:
#   chmod +x run_validation.sh
#   ./run_validation.sh                      # uses ./A065992_v5 in CWD
#   ./run_validation.sh /path/to/A065992_v5  # explicit binary path
#
# Output:
#   validation_YYYYMMDD_HHMMSS.log   human-readable structured log
#   validation_YYYYMMDD_HHMMSS.json  machine-readable summary (for Sofia)
#
# Exit codes:
#   0  all tests passed AND probe throughput >= threshold
#   1  one or more tests failed (DO NOT launch production run)
#   2  build failed (nothing ran)
#   3  binary not found and build not attempted
#
# Throughput calibration (Ryzen 9 7940HS, measured 2026-05-13):
#   single-core:  268 M c/s
#   16 threads:   2.0 G c/s  with --chunk-m 10
#   NOTE: default chunk_m=1000 does NOT balance threads at m~1.4e6
#         Always use --chunk-m 10 for production ranges.
# =============================================================================

set -uo pipefail

# ---------------------------------------------------------------------------
# CONFIG
# ---------------------------------------------------------------------------

BINARY="${1:-./A065992_v5}"

# Throughput probe parameters — calibrated on Ryzen 9 7940HS 2026-05-13
PROBE_KMIN=2000000000001
PROBE_KMAX=2010000000000
PROBE_THREADS=16
PROBE_CHUNK_M=10
PROBE_MIN_TP=1500000000       # 1.5 G c/s: abort (campaign would exceed 18h)
PROBE_TARGET_TP=2000000000    # 2.0 G c/s: measured central value

REG_THREADS=16

TIMESTAMP=$(date +"%Y%m%d_%H%M%S")
LOG="validation_${TIMESTAMP}.log"
JSON="validation_${TIMESTAMP}.json"

TMPDIR_LOCAL=$(mktemp -d /tmp/a065992_val_XXXXXX)
trap 'rm -rf "$TMPDIR_LOCAL"' EXIT

# ---------------------------------------------------------------------------
# HELPERS
# ---------------------------------------------------------------------------

if [ -t 1 ]; then
    RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'
    CYAN='\033[0;36m'; BOLD='\033[1m'; RESET='\033[0m'
else
    RED=''; GREEN=''; YELLOW=''; CYAN=''; BOLD=''; RESET=''
fi

log()     { echo -e "$*" | tee -a "$LOG"; }

section() {
    log ""
    log "${CYAN}${BOLD}════════════════════════════════════════════════════════${RESET}"
    log "${CYAN}${BOLD}  $*${RESET}"
    log "${CYAN}${BOLD}════════════════════════════════════════════════════════${RESET}"
}

PASS_COUNT=0; FAIL_COUNT=0
declare -A TEST_RESULTS TEST_DETAILS TEST_ELAPSED

pass() {
    local id="$1" msg="$2" elapsed="${3:-}"
    PASS_COUNT=$((PASS_COUNT+1))
    TEST_RESULTS["$id"]="PASS"; TEST_DETAILS["$id"]="$msg"; TEST_ELAPSED["$id"]="${elapsed:-0}"
    log "  ${GREEN}✓ $id PASS${RESET}  $msg${elapsed:+ (${elapsed}s)}"
}

fail() {
    local id="$1" msg="$2" elapsed="${3:-}"
    FAIL_COUNT=$((FAIL_COUNT+1))
    TEST_RESULTS["$id"]="FAIL"; TEST_DETAILS["$id"]="$msg"; TEST_ELAPSED["$id"]="${elapsed:-0}"
    log "  ${RED}✗ $id FAIL${RESET}  $msg${elapsed:+ (${elapsed}s)}"
}

elapsed_since() { echo $(( $(date +%s) - $1 )); }

# Parse a key=value field from the binary's "done:" line using awk
# Usage: parse_field "done: ..." "candidates"
parse_field() {
    echo "$1" | awk -F"${2}=" '{print $2}' | awk '{print $1}'
}

# ---------------------------------------------------------------------------
# HEADER
# ---------------------------------------------------------------------------

log "# A065992_v5 — Validation Report"
log "# Generated: $(date -u '+%Y-%m-%d %H:%M:%S UTC')"
log "# Host:      $(hostname) — $(uname -rm)"
log "# Binary:    $BINARY"
log "# Log:       $LOG  |  JSON: $JSON"

# ---------------------------------------------------------------------------
# STEP 0 — Build / locate binary
# ---------------------------------------------------------------------------

section "STEP 0 — Build / locate binary"

AUTO_BUILT=false
SOURCE="A065992_v5.c"

if [ ! -x "$BINARY" ]; then
    if [ -f "$SOURCE" ]; then
        log "  Binary not found. Building from $SOURCE ..."
        BUILD_CMD="gcc-13 -std=c17 -O3 -march=znver4 -mtune=znver4 -flto \
-funroll-loops -fomit-frame-pointer -fopenmp \
-Wall -Wextra -Wshadow -Wconversion -Wdouble-promotion -Wno-unknown-pragmas \
-o A065992_v5 $SOURCE -lm"
        log "  $BUILD_CMD"
        T0=$(date +%s)
        if eval "$BUILD_CMD" >> "$LOG" 2>&1; then
            log "  ${GREEN}Build OK${RESET} ($(elapsed_since $T0)s)"
            BINARY="./A065992_v5"; AUTO_BUILT=true
        else
            log "  ${RED}Build FAILED${RESET}"
            echo '{"build":"FAIL","tests":{},"probe":{},"verdict":"BUILD_FAILED"}' > "$JSON"
            exit 2
        fi
    else
        log "  ${RED}Binary '$BINARY' not found and '$SOURCE' not present.${RESET}"
        exit 3
    fi
else
    log "  Found: $BINARY  ($(du -sh "$BINARY" | cut -f1), $(date -r "$BINARY" '+%Y-%m-%d %H:%M:%S'))"
fi

# ---------------------------------------------------------------------------
# T1 — Known small replay (10 hits up to 10^6)
# ---------------------------------------------------------------------------

section "T1 — Known small replay (k ≤ 10^6, expected 10 hits)"

T0=$(date +%s)
STDOUT=$("$BINARY" --kmin 2 --kmax 1000000 --threads 2 --quiet 2>>"$LOG")
TELAPSED=$(elapsed_since $T0)
N=$(echo "$STDOUT" | grep -c 'k=' || true)
HITS_T1=$(echo "$STDOUT" | awk -F'k=' '{for(i=2;i<=NF;i++){split($i,a," ");printf "%s ",a[1]}}')
EXPECTED_T1="6 12 31 40 411 1638 2352 9465 263284 647498 "

if [ "$N" -eq 10 ] && [ "$HITS_T1" = "$EXPECTED_T1" ]; then
    pass T1 "10 hits, all correct: 6 12 31 40 411 1638 2352 9465 263284 647498" $TELAPSED
elif [ "$N" -eq 10 ]; then
    fail T1 "count=10 but values wrong. Got: $HITS_T1" $TELAPSED
else
    fail T1 "hit count=$N (expected 10)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T2 — Up to 10^8 (19 hits)
# ---------------------------------------------------------------------------

section "T2 — Extended replay (k ≤ 10^8, expected 19 hits)"

T2_OUT="$TMPDIR_LOCAL/T2.txt"
T0=$(date +%s)
"$BINARY" --kmin 2 --kmax 100000000 --threads $REG_THREADS \
    --output "$T2_OUT" --quiet >> "$LOG" 2>&1
TELAPSED=$(elapsed_since $T0)
N=$(wc -l < "$T2_OUT" 2>/dev/null || echo 0)
EXPECTED_T2="6 12 31 40 411 1638 2352 9465 263284 647498 1227466 3179974 4027111 5382959 29444851 32585267 50402546 52610042 98185445 "
HITS_T2=$(awk -F'k=' '{for(i=2;i<=NF;i++){split($i,a," ");printf "%s ",a[1]}}' "$T2_OUT" 2>/dev/null || true)

if [ "$N" -eq 19 ] && [ "$HITS_T2" = "$EXPECTED_T2" ]; then
    pass T2 "19 hits, all correct" $TELAPSED
elif [ "$N" -eq 19 ]; then
    fail T2 "count=19 but values wrong. Got: $HITS_T2" $TELAPSED
else
    fail T2 "hit count=$N (expected 19)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T3 — Thread-count determinism
# ---------------------------------------------------------------------------

section "T3 — Thread-count determinism (1 vs $REG_THREADS threads, k ≤ 5×10^7)"

T3A="$TMPDIR_LOCAL/T3a.txt"; T3B="$TMPDIR_LOCAL/T3b.txt"
T0=$(date +%s)
"$BINARY" --kmin 2 --kmax 50000000 --threads 1            --output "$T3A" --quiet >> "$LOG" 2>&1
"$BINARY" --kmin 2 --kmax 50000000 --threads $REG_THREADS --output "$T3B" --quiet >> "$LOG" 2>&1
TELAPSED=$(elapsed_since $T0)

if diff -q "$T3A" "$T3B" > /dev/null 2>&1; then
    pass T3 "identical output ($(wc -l < "$T3A") hits), 1 vs $REG_THREADS threads" $TELAPSED
else
    fail T3 "outputs differ. Diff: $(diff "$T3A" "$T3B" | head -5)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T4 — Segmentation equivalence
# ---------------------------------------------------------------------------

section "T4 — Segmentation equivalence (5×200000 segments vs k ≤ 10^6)"

T4_WHOLE="$TMPDIR_LOCAL/T4_whole.txt"; T4_SEGS="$TMPDIR_LOCAL/T4_segs.txt"
T0=$(date +%s)
"$BINARY" --kmin 2 --kmax 1000000 --threads $REG_THREADS \
    --output "$T4_WHOLE" --quiet >> "$LOG" 2>&1
for i in 0 1 2 3 4; do
    "$BINARY" --kmin 2 --kmax 1000000 --segment-size 200000 --segment-index "$i" \
        --threads $REG_THREADS --output "$TMPDIR_LOCAL/T4_seg${i}.txt" --quiet >> "$LOG" 2>&1
done
cat "$TMPDIR_LOCAL"/T4_seg*.txt | sort -t= -k2,2n -u > "$T4_SEGS"
TELAPSED=$(elapsed_since $T0)

if diff -q "$T4_WHOLE" "$T4_SEGS" > /dev/null 2>&1; then
    pass T4 "segmented union == whole-range output" $TELAPSED
else
    fail T4 "segmented union differs. Diff: $(diff "$T4_WHOLE" "$T4_SEGS" | head -5)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T5 — Resume integrity
# ---------------------------------------------------------------------------

section "T5 — Resume integrity (checkpoint at 3×10^7, resume to 10^8)"

T5_CKPT="$TMPDIR_LOCAL/T5_ckpt.json"; T5_HITS="$TMPDIR_LOCAL/T5_hits.txt"
T0=$(date +%s)
"$BINARY" --kmin 2 --kmax 30000000  --threads $REG_THREADS \
    --checkpoint "$T5_CKPT" --output "$T5_HITS" --quiet >> "$LOG" 2>&1
"$BINARY" --kmin 2 --kmax 100000000 --threads $REG_THREADS \
    --resume "$T5_CKPT" --output "$T5_HITS" --quiet >> "$LOG" 2>&1
TELAPSED=$(elapsed_since $T0)
N5=$(sort -u "$T5_HITS" 2>/dev/null | wc -l || echo 0)

if [ "$N5" -eq 19 ]; then
    pass T5 "19 hits after checkpoint+resume (deduped with sort -u)" $TELAPSED
else
    fail T5 "hit count after resume=$N5 (expected 19)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T6 — Statistics audit
# ---------------------------------------------------------------------------

section "T6 — Statistics audit (k ≤ 10^8, 8 threads)"

T6_OUT="$TMPDIR_LOCAL/T6_hits.txt"
T6_LOG="$TMPDIR_LOCAL/T6.err"
T0=$(date +%s)
set +e
"$BINARY" --kmin 2 --kmax 100000000 --threads 8 --output "$T6_OUT" 2>"$T6_LOG"
RC_T6=$?
set -e
TELAPSED=$(elapsed_since $T0)
cat "$T6_LOG" >> "$LOG"

DONE_LINE=$(grep 'done:' "$T6_LOG" 2>/dev/null | tail -1 || true)
CAND=$(parse_field "$DONE_LINE" "candidates"); CAND=${CAND:-0}
HITS=$(parse_field "$DONE_LINE" "hits");       HITS=${HITS:-0}
MASK=$(parse_field "$DONE_LINE" "mask");       MASK=${MASK:-0}
QR=$(  parse_field "$DONE_LINE" "qr");         QR=${QR:-0}
TP_T6=$(parse_field "$DONE_LINE" "throughput"); TP_T6=${TP_T6:-0}

log "    candidates=$CAND  mask=$MASK  qr=$QR  hits=$HITS"

T6_PASS=true
[ "$CAND" -eq 99999999 ] || { T6_PASS=false; log "    ${RED}FAIL: candidates=$CAND expected 99999999${RESET}"; }
[ "$HITS" -eq 19       ] || { T6_PASS=false; log "    ${RED}FAIL: hits=$HITS expected 19${RESET}"; }

if [ "$MASK" -gt 0 ]; then
    MASK_PCT=$(LC_NUMERIC=C awk "BEGIN{printf \"%.2f\", 100*$MASK/$CAND}")
    log "    mask survival = ${MASK_PCT}%  (theoretical 11.11%)"
    MASK_OK=$(LC_NUMERIC=C awk "BEGIN{print ($MASK_PCT >= 10.5 && $MASK_PCT <= 11.7) ? 1 : 0}")
    [ "$MASK_OK" -eq 1 ] || { T6_PASS=false; log "    ${RED}FAIL: mask%=${MASK_PCT} outside [10.5,11.7]${RESET}"; }
fi
if [ "$QR" -gt 0 ]; then
    QR_PCT=$(LC_NUMERIC=C awk "BEGIN{printf \"%.3f\", 100*$QR/$CAND}")
    log "    QR survival = ${QR_PCT}%  (theoretical ~1.66%)"
    QR_OK=$(LC_NUMERIC=C awk "BEGIN{print ($QR_PCT >= 1.2 && $QR_PCT <= 2.1) ? 1 : 0}")
    [ "$QR_OK" -eq 1 ] || { T6_PASS=false; log "    ${RED}FAIL: qr%=${QR_PCT} outside [1.2,2.1]${RESET}"; }
fi
log "    throughput = ${TP_T6} cand/s"

if $T6_PASS; then pass T6 "candidates/mask/qr/hits all within expected ranges" $TELAPSED
else          fail T6 "one or more statistics out of range (see above)" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T7 — High-range sanity
# ---------------------------------------------------------------------------

section "T7 — High-range sanity (k ∈ [99999999999990, 100000000000010])"

T7_OUT="$TMPDIR_LOCAL/T7.txt"; T7_ERR="$TMPDIR_LOCAL/T7.err"
T0=$(date +%s)
set +e
"$BINARY" --kmin 99999999999990 --kmax 100000000000010 \
    --threads $REG_THREADS --chunk-m 10 --output "$T7_OUT" --quiet 2>"$T7_ERR"
RC7=$?
set -e
TELAPSED=$(elapsed_since $T0)

if [ "$RC7" -eq 0 ]; then
    pass T7 "no crash, exit 0, $(wc -l < "$T7_OUT") hits in window" $TELAPSED
else
    fail T7 "non-zero exit ($RC7). stderr: $(head -3 "$T7_ERR")" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T8 — Fatal r_hi overflow guard
# ---------------------------------------------------------------------------

section "T8 — Fatal guard: r_hi overflow (k_max > 4.6×10^18)"

T8_ERR="$TMPDIR_LOCAL/T8.err"
T0=$(date +%s)
set +e
"$BINARY" --kmin 4611686018427387904 --kmax 4611686018427388000 \
    --quiet > /dev/null 2>"$T8_ERR"
RC8=$?
set -e
TELAPSED=$(elapsed_since $T0)

if [ "$RC8" -eq 2 ] && grep -q 'r_hi exceed UINT32_MAX' "$T8_ERR" 2>/dev/null; then
    pass T8 "exit 2, correct fatal message in stderr" $TELAPSED
elif [ "$RC8" -eq 2 ]; then
    fail T8 "exit 2 but message not found. stderr: $(head -2 "$T8_ERR")" $TELAPSED
else
    fail T8 "exit $RC8 (expected 2). stderr: $(head -2 "$T8_ERR")" $TELAPSED
fi

# ---------------------------------------------------------------------------
# T9 — Patch I: checkpoint write to read-only directory
# ---------------------------------------------------------------------------

section "T9 — Patch I: checkpoint write failure is fatal (read-only dir)"

T9_DIR="$TMPDIR_LOCAL/T9_ro"; T9_ERR="$TMPDIR_LOCAL/T9.err"
mkdir -p "$T9_DIR" && chmod 555 "$T9_DIR"
T0=$(date +%s)
set +e
"$BINARY" --kmin 2 --kmax 50000000 --threads 4 \
    --checkpoint "$T9_DIR/ckpt.json" --quiet 2>"$T9_ERR"
RC9=$?
chmod 755 "$T9_DIR"
set -e
TELAPSED=$(elapsed_since $T0)

if [ "$RC9" -ne 0 ] && grep -q 'checkpoint write failed' "$T9_ERR" 2>/dev/null; then
    pass T9 "non-zero exit ($RC9), correct fatal message in stderr" $TELAPSED
elif [ "$RC9" -ne 0 ]; then
    fail T9 "non-zero exit ($RC9) but message not found. stderr: $(head -2 "$T9_ERR")" $TELAPSED
else
    fail T9 "exit 0 — checkpoint failure NOT detected" $TELAPSED
fi

# ---------------------------------------------------------------------------
# THROUGHPUT PROBE
# ---------------------------------------------------------------------------

section "THROUGHPUT PROBE — [2×10¹², 2.01×10¹²], $PROBE_THREADS threads, chunk-m=$PROBE_CHUNK_M"

log "  expected candidates ≈ $(echo "$PROBE_KMAX - $PROBE_KMIN" | bc)"
log "  abort threshold  : $PROBE_MIN_TP c/s  (1.5×10⁹)"
log "  expected central : $PROBE_TARGET_TP c/s  (2.0×10⁹, measured on Ryzen 9 7940HS)"
log "  (~5 minutes — do not interrupt)"

PROBE_OUT="$TMPDIR_LOCAL/probe.txt"; PROBE_ERR="$TMPDIR_LOCAL/probe.err"
T0_PROBE=$(date +%s)
set +e
"$BINARY" --kmin $PROBE_KMIN --kmax $PROBE_KMAX \
    --threads $PROBE_THREADS --chunk-m $PROBE_CHUNK_M \
    --output "$PROBE_OUT" --quiet 2>"$PROBE_ERR"
RC_PROBE=$?
set -e
cat "$PROBE_ERR" >> "$LOG"

PROBE_ELAPSED=$(elapsed_since $T0_PROBE)
PROBE_CANDIDATES=$(echo "$PROBE_KMAX - $PROBE_KMIN + 1" | bc)

PROBE_DONE=$(grep 'done:' "$PROBE_ERR" 2>/dev/null | tail -1 || true)
PROBE_TP_RAW=$(parse_field "$PROBE_DONE" "throughput")
PROBE_TP_INT=$(echo "${PROBE_TP_RAW:-0}" | awk '{printf "%d", $1}')
PROBE_HITS=$(wc -l < "$PROBE_OUT" 2>/dev/null || echo 0)

if [ "${PROBE_TP_INT:-0}" -eq 0 ] && [ "$PROBE_ELAPSED" -gt 0 ]; then
    PROBE_TP_INT=$(echo "$PROBE_CANDIDATES / $PROBE_ELAPSED" | bc)
    PROBE_TP_RAW="${PROBE_TP_INT} (wall-clock estimate — done: line not found)"
fi

log "  exit=$RC_PROBE  elapsed=${PROBE_ELAPSED}s  tp=$PROBE_TP_RAW c/s  hits=$PROBE_HITS"

CAMPAIGN_CAND=98000000000000
PROJ_HOURS="N/A"
if [ "${PROBE_TP_INT:-0}" -gt 0 ]; then
    PROJ_SECONDS=$(echo "$CAMPAIGN_CAND / $PROBE_TP_INT" | bc)
    PROJ_HOURS=$(LC_NUMERIC=C awk "BEGIN{printf \"%.1f\", $PROJ_SECONDS/3600}")
    log "  projected wall-clock for [2×10¹², 10¹⁴]: ~${PROJ_HOURS} h"
    if LC_NUMERIC=C awk "BEGIN{exit ($PROJ_HOURS < 24) ? 0 : 1}"; then
        log "  ${GREEN}under T_COMFORT (24 h) ✓${RESET}"
    elif LC_NUMERIC=C awk "BEGIN{exit ($PROJ_HOURS < 70) ? 0 : 1}"; then
        log "  ${YELLOW}between T_COMFORT and T_STOP — acceptable ✓${RESET}"
    else
        log "  ${RED}over T_STOP (70 h) — campaign not advisable${RESET}"
    fi
fi

PROBE_PASS=false
if [ "$RC_PROBE" -ne 0 ]; then
    fail PROBE "binary exited non-zero ($RC_PROBE)" $PROBE_ELAPSED
elif [ "${PROBE_TP_INT:-0}" -ge "$PROBE_MIN_TP" ]; then
    PROBE_PASS=true
    if [ "${PROBE_TP_INT:-0}" -ge "$PROBE_TARGET_TP" ]; then
        pass PROBE "tp=$PROBE_TP_RAW c/s ≥ target $PROBE_TARGET_TP" $PROBE_ELAPSED
    else
        pass PROBE "tp=$PROBE_TP_RAW c/s ≥ abort threshold (below target — acceptable)" $PROBE_ELAPSED
    fi
else
    fail PROBE "tp=$PROBE_TP_RAW c/s < abort threshold $PROBE_MIN_TP — DO NOT LAUNCH" $PROBE_ELAPSED
fi

# ---------------------------------------------------------------------------
# FINAL SUMMARY
# ---------------------------------------------------------------------------

section "FINAL SUMMARY"

TOTAL=$((PASS_COUNT + FAIL_COUNT))
log "  Tests: $TOTAL   ${GREEN}Passed: $PASS_COUNT${RESET}   ${RED}Failed: $FAIL_COUNT${RESET}"
log ""
log "  ┌─────────┬────────┬──────────────────────────────────────────┐"
log "  │ Test    │ Result │ Note                                     │"
log "  ├─────────┼────────┼──────────────────────────────────────────┤"
for ID in T1 T2 T3 T4 T5 T6 T7 T8 T9 PROBE; do
    R="${TEST_RESULTS[$ID]:-N/A}"
    D="${TEST_DETAILS[$ID]:-}"; D_SHORT=$(echo "$D" | cut -c1-40)
    if [ "$R" = "PASS" ]; then COL="$GREEN"; else COL="$RED"; fi
    printf "  │ %-7s │ %b%-6s%b │ %-40s │\n" "$ID" "$COL" "$R" "$RESET" "$D_SHORT" | tee -a "$LOG"
done
log "  └─────────┴────────┴──────────────────────────────────────────┘"
log ""

if [ "$FAIL_COUNT" -eq 0 ]; then
    VERDICT="GO — READY FOR PRODUCTION RUN"
    log "  ${GREEN}${BOLD}▶ VERDICT: $VERDICT${RESET}"
    FINAL_RC=0
elif [ "${TEST_RESULTS[PROBE]:-FAIL}" = "FAIL" ] && [ "$FAIL_COUNT" -eq 1 ]; then
    VERDICT="NO-GO — PROBE THROUGHPUT TOO LOW (all regression tests passed)"
    log "  ${YELLOW}${BOLD}▶ VERDICT: $VERDICT${RESET}"
    FINAL_RC=1
else
    VERDICT="NO-GO — $FAIL_COUNT TEST(S) FAILED"
    log "  ${RED}${BOLD}▶ VERDICT: $VERDICT${RESET}"
    FINAL_RC=1
fi

if $PROBE_PASS && [ "$PROJ_HOURS" != "N/A" ]; then
    log "  Campaign: ~${PROJ_HOURS} h at $PROBE_TP_RAW c/s — launch with: ./run_campaign.sh"
fi

log "  Log: $LOG  |  JSON: $JSON"

# ---------------------------------------------------------------------------
# JSON SUMMARY
# ---------------------------------------------------------------------------

{
printf '{\n'
printf '  "generated": "%s",\n'  "$(date -u '+%Y-%m-%dT%H:%M:%SZ')"
printf '  "binary": "%s",\n'     "$BINARY"
printf '  "auto_built": %s,\n'   "$AUTO_BUILT"
printf '  "host": "%s",\n'       "$(hostname)"
printf '  "tests": {\n'
COMMA=""
for ID in T1 T2 T3 T4 T5 T6 T7 T8 T9; do
    R="${TEST_RESULTS[$ID]:-N/A}"
    D="${TEST_DETAILS[$ID]:-}"; D="${D//\"/\\\"}"
    E="${TEST_ELAPSED[$ID]:-0}"
    printf '%s    "%s": {"result": "%s", "elapsed_s": %s, "detail": "%s"}' \
        "$COMMA" "$ID" "$R" "$E" "$D"
    COMMA=",\n"
done
printf '\n  },\n'
printf '  "probe": {\n'
printf '    "result": "%s",\n'        "${TEST_RESULTS[PROBE]:-N/A}"
printf '    "throughput_raw": "%s",\n' "${PROBE_TP_RAW:-N/A}"
printf '    "throughput_int": %d,\n'   "${PROBE_TP_INT:-0}"
printf '    "elapsed_s": %d,\n'        "${PROBE_ELAPSED:-0}"
printf '    "proj_hours": "%s",\n'     "${PROJ_HOURS:-N/A}"
printf '    "threshold": %d,\n'        "$PROBE_MIN_TP"
printf '    "target": %d\n'            "$PROBE_TARGET_TP"
printf '  },\n'
printf '  "summary": {\n'
printf '    "pass": %d,\n'   "$PASS_COUNT"
printf '    "fail": %d,\n'   "$FAIL_COUNT"
printf '    "total": %d,\n'  "$TOTAL"
printf '    "verdict": "%s"\n' "$VERDICT"
printf '  }\n'
printf '}\n'
} > "$JSON"

exit $FINAL_RC
