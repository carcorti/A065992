#!/usr/bin/env bash
# =============================================================================
# run_campaign.sh — A065992_v5 campagna segmentata [2×10¹², 10¹⁴]
#
# Struttura: 14 segmenti da ~7.2×10¹² candidati ciascuno (~1h/segmento)
# Throughput calibrato: 2.0 G c/s a 16 thread con --chunk-m 10
# Tempo totale atteso: ~14 ore
#
# Uso:
#   ./run_campaign.sh           # esegue tutti i segmenti in sequenza
#   ./run_campaign.sh 0         # esegue solo il segmento 0
#   ./run_campaign.sh 3 7       # esegue segmenti da 3 a 7 inclusi
#
# Output:
#   campaign/seg_NN/hits.txt        hit trovati nel segmento
#   campaign/seg_NN/ckpt.json       checkpoint per resume
#   campaign/seg_NN/run.log         log del segmento
#   campaign/campaign_hits.txt      risultato finale consolidato (post-run)
# =============================================================================

set -uo pipefail

BINARY="${BINARY:-./A065992_v5}"
THREADS=16
CHUNK_M=10
OUTDIR="campaign"

# Range campagna
KMIN=2000000000001        # 2×10¹²+1  (oltre il bound noto a(24) > 2×10¹²)
KMAX=100000000000000      # 10¹⁴

# Segmentazione: 14 segmenti da 7.2×10¹² candidati ~ 1h ciascuno
SEG_SIZE=7200000000000
NSEG=14

# ---------------------------------------------------------------------------
# HELPERS
# ---------------------------------------------------------------------------

if [ -t 1 ]; then
    RED='\033[0;31m'; GREEN='\033[0;32m'; YELLOW='\033[1;33m'
    CYAN='\033[0;36m'; BOLD='\033[1m'; RESET='\033[0m'
else
    RED=''; GREEN=''; YELLOW=''; CYAN=''; BOLD=''; RESET=''
fi

log() { echo -e "$(date '+%H:%M:%S')  $*"; }

elapsed_hms() {
    local s=$1
    printf "%dh%02dm%02ds" $((s/3600)) $(( (s%3600)/60 )) $((s%60))
}

# ---------------------------------------------------------------------------
# PRE-CHECK
# ---------------------------------------------------------------------------

if [ ! -x "$BINARY" ]; then
    echo "ERROR: binary '$BINARY' not found or not executable."
    echo "  Set BINARY=/path/to/A065992_v5 or run from the src directory."
    exit 1
fi

mkdir -p "$OUTDIR"

# Segmenti da eseguire
SEG_START=0
SEG_END=$((NSEG - 1))

if [ $# -eq 1 ]; then
    SEG_START=$1; SEG_END=$1
elif [ $# -eq 2 ]; then
    SEG_START=$1; SEG_END=$2
fi

log "════════════════════════════════════════════"
log "  A065992_v5 — Production Campaign"
log "  Range: [$KMIN, $KMAX]"
log "  Segments: $SEG_START–$SEG_END of 0–$((NSEG-1))"
log "  Binary: $BINARY"
log "  Threads: $THREADS  chunk-m: $CHUNK_M"
log "════════════════════════════════════════════"

CAMPAIGN_START=$(date +%s)
TOTAL_HITS=0
FAILED_SEGS=""

# ---------------------------------------------------------------------------
# LOOP SEGMENTI
# ---------------------------------------------------------------------------

for SEG in $(seq $SEG_START $SEG_END); do

    # Calcola bounds del segmento
    SEG_KMIN=$(echo "$KMIN + $SEG * $SEG_SIZE" | bc)
    SEG_KMAX_RAW=$(echo "$SEG_KMIN + $SEG_SIZE - 1" | bc)
    # Clamp all'ultimo k valido
    SEG_KMAX=$(echo "if ($SEG_KMAX_RAW > $KMAX) $KMAX else $SEG_KMAX_RAW" | bc)

    # Se il segmento è oltre il KMAX, stop
    if [ "$(echo "$SEG_KMIN > $KMAX" | bc)" -eq 1 ]; then
        log "Segment $SEG: start $SEG_KMIN > KMAX $KMAX — stopping."
        break
    fi

    SEGDIR="$OUTDIR/seg_$(printf '%02d' $SEG)"
    mkdir -p "$SEGDIR"

    HITS_FILE="$SEGDIR/hits.txt"
    CKPT_FILE="$SEGDIR/ckpt.json"
    RUN_LOG="$SEGDIR/run.log"

    SEG_LABEL="Segment $(printf '%02d' $SEG)/$((NSEG-1))"
    log "${CYAN}${BOLD}>>> $SEG_LABEL  [$SEG_KMIN, $SEG_KMAX]${RESET}"

    # Resume se checkpoint esiste
    RESUME_FLAG=""
    if [ -f "$CKPT_FILE" ]; then
        log "  Checkpoint found — resuming"
        RESUME_FLAG="--resume $CKPT_FILE"
    fi

    T0_SEG=$(date +%s)
    set +e
    "$BINARY" \
        --kmin "$SEG_KMIN" --kmax "$SEG_KMAX" \
        --threads $THREADS \
        --chunk-m $CHUNK_M \
        --checkpoint "$CKPT_FILE" \
        --output "$HITS_FILE" \
        --progress-step 10000000000 \
        $RESUME_FLAG \
        2>>"$RUN_LOG"
    RC=$?
    set -e
    SEG_ELAPSED=$(( $(date +%s) - T0_SEG ))

    if [ "$RC" -eq 0 ]; then
        SEG_HITS=$(wc -l < "$HITS_FILE" 2>/dev/null || echo 0)
        TOTAL_HITS=$((TOTAL_HITS + SEG_HITS))
        log "  ${GREEN}✓ DONE${RESET}  $(elapsed_hms $SEG_ELAPSED)  hits=$SEG_HITS  total_so_far=$TOTAL_HITS"
        # Stampa gli hit trovati in questo segmento
        if [ "$SEG_HITS" -gt 0 ]; then
            log "  ${YELLOW}${BOLD}*** HIT(S) FOUND in $SEG_LABEL ***${RESET}"
            cat "$HITS_FILE" | while IFS= read -r line; do log "    $line"; done
        fi
    else
        log "  ${RED}✗ FAILED (exit $RC) after $(elapsed_hms $SEG_ELAPSED) — see $RUN_LOG${RESET}"
        FAILED_SEGS="$FAILED_SEGS $SEG"
    fi

done

# ---------------------------------------------------------------------------
# CONSOLIDAMENTO FINALE
# ---------------------------------------------------------------------------

CAMPAIGN_ELAPSED=$(( $(date +%s) - CAMPAIGN_START ))
log ""
log "════════════════════════════════════════════"
log "  CAMPAIGN COMPLETE"
log "  Total time   : $(elapsed_hms $CAMPAIGN_ELAPSED)"
log "  Total hits   : $TOTAL_HITS"
if [ -n "${FAILED_SEGS# }" ]; then
    log "  ${RED}Failed segments: $FAILED_SEGS${RESET}"
fi
log "════════════════════════════════════════════"

# Consolida tutti gli hit in un file finale ordinato
FINAL="$OUTDIR/campaign_hits.txt"
cat "$OUTDIR"/seg_*/hits.txt 2>/dev/null | sort -t= -k2,2n -u > "$FINAL" || true
FINAL_COUNT=$(wc -l < "$FINAL" 2>/dev/null || echo 0)
log "  Consolidated hits → $FINAL  ($FINAL_COUNT entries)"

if [ "$FINAL_COUNT" -gt 0 ]; then
    log ""
    log "  ${YELLOW}${BOLD}RESULTS (verify with PARI/GP before OEIS submission):${RESET}"
    cat "$FINAL" | while IFS= read -r line; do log "    $line"; done
fi

if [ -n "${FAILED_SEGS# }" ]; then
    log ""
    log "  ${YELLOW}To re-run failed segments:${RESET}"
    for S in $FAILED_SEGS; do
        log "    ./run_campaign.sh $S $S"
    done
    exit 1
fi

exit 0
