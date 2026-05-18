#!/usr/bin/env python3
"""
audit_coverage.py  —  Coverage and integrity audit for A065992 campaigns.

Verifies that:
  1. The 28 segments in segment_manifest.json form a gapless, non-overlapping
     partition of (2_000_000_000_000, 200_000_000_000_000].
  2. The SHA-256 checksums of every campaign file match checksums.sha256.
  3. The hits reported in the manifest agree with the hits.txt files.

Usage (from the repository root):
    python3 scripts/audit_coverage.py

Exit code 0 = all checks passed.  Non-zero = at least one failure.
"""

import hashlib
import json
import sys
from pathlib import Path

REPO_ROOT    = Path(__file__).resolve().parent.parent
MANIFEST     = REPO_ROOT / "data" / "segment_manifest.json"
CHECKSUM_FILE= REPO_ROOT / "data" / "checksums.sha256"
# Campaign zip directories: data/campaign1/ and data/campaign2/
# Expected structure: data/campaign{c}/seg_{ss}/{ckpt.json,hits.txt,run.log}
CAMPAIGN_DIR = REPO_ROOT / "data"

GLOBAL_KMIN  = 2_000_000_000_000
GLOBAL_KMAX  = 200_000_000_000_000

errors = []

# ── 1. Load manifest ─────────────────────────────────────────────────────────
print("Loading segment manifest …")
with open(MANIFEST) as f:
    manifest = json.load(f)

segments = sorted(manifest["segments"], key=lambda s: s["k_min"])
assert len(segments) == 28, f"Expected 28 segments, got {len(segments)}"

# ── 2. Coverage check ────────────────────────────────────────────────────────
print("Checking coverage …")
prev_kmax = GLOBAL_KMIN  # first segment must start at GLOBAL_KMIN + 1

for seg in segments:
    sid   = seg["segment_id"]
    kmin  = seg["k_min"]
    kmax  = seg["k_max"]
    if kmin != prev_kmax + 1:
        errors.append(
            f"[COVERAGE] {sid}: expected k_min={prev_kmax+1}, got {kmin}"
        )
    if kmax <= kmin:
        errors.append(f"[COVERAGE] {sid}: k_max={kmax} <= k_min={kmin}")
    prev_kmax = kmax

if prev_kmax != GLOBAL_KMAX:
    errors.append(
        f"[COVERAGE] Final k_max={prev_kmax}, expected {GLOBAL_KMAX}"
    )

# ── 3. Checksum verification ─────────────────────────────────────────────────
print("Verifying SHA-256 checksums …")
expected = {}
with open(CHECKSUM_FILE) as f:
    for line in f:
        line = line.strip()
        if not line:
            continue
        digest, path = line.split("  ", 1)
        expected[path] = digest

for seg in segments:
    c   = seg["campaign"]
    s   = seg["segment"]
    sid = seg["segment_id"]
    seg_dir = CAMPAIGN_DIR / f"campaign{c}" / f"seg_{s:02d}"
    for fname in ["ckpt.json", "hits.txt", "run.log"]:
        fpath = seg_dir / fname
        key   = f"{sid}/{fname}"
        if not fpath.exists():
            errors.append(f"[CHECKSUM] Missing file: {fpath}")
            continue
        h = hashlib.sha256()
        with open(fpath, "rb") as f:
            h.update(f.read())
        actual = h.hexdigest()
        if key not in expected:
            errors.append(f"[CHECKSUM] No expected digest for {key}")
        elif actual != expected[key]:
            errors.append(
                f"[CHECKSUM] MISMATCH {key}\n"
                f"  expected: {expected[key]}\n"
                f"  actual:   {actual}"
            )

# ── 4. Hits consistency ───────────────────────────────────────────────────────
print("Checking hit consistency …")
for seg in segments:
    c   = seg["campaign"]
    s   = seg["segment"]
    sid = seg["segment_id"]
    hits_file = CAMPAIGN_DIR / f"campaign{c}" / f"seg_{s:02d}" / "hits.txt"
    if not hits_file.exists():
        continue
    file_hits = []
    with open(hits_file) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = {p.split("=")[0]: int(p.split("=")[1])
                     for p in line.split()}
            file_hits.append(parts["k"])
    manifest_hits = [h["k"] for h in seg.get("hits", [])]
    if sorted(file_hits) != sorted(manifest_hits):
        errors.append(
            f"[HITS] {sid}: manifest hits {manifest_hits} "
            f"!= file hits {file_hits}"
        )

# ── 5. Report ────────────────────────────────────────────────────────────────
print()
if errors:
    print(f"AUDIT FAILED — {len(errors)} error(s):")
    for e in errors:
        print(" ", e)
    sys.exit(1)
else:
    total_candidates = sum(s["total_candidates"] for s in segments)
    total_hits = sum(s["hit_count"] for s in segments)
    print("AUDIT PASSED")
    print(f"  Segments    : {len(segments)}")
    print(f"  Range       : ({GLOBAL_KMIN:,}, {GLOBAL_KMAX:,}]")
    print(f"  Candidates  : {total_candidates:,}")
    print(f"  Hits        : {total_hits}")
    sys.exit(0)
