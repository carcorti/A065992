# Computational Extension of OEIS A065992

This repository contains the code, data, selected campaign outputs, validation scripts, and accompanying paper for a computational extension of [OEIS A065992](https://oeis.org/A065992), the sequence of integers `k` for which the sum of the non-square integers in `[1,k]` is a perfect square.

The accompanying paper reports five new terms:

```text
a(24) =   3694426228705
a(25) =   8033724659186
a(26) =  15902945574636
a(27) =  86370169827941
a(28) = 168774383167766
```

Together with the exhaustive computation over the interval

```text
(2 * 10^12, 2 * 10^14]
```

this establishes the verified bound

```text
a(29) > 2 * 10^14.
```

## Mathematical definition

For a positive integer `k`, let `S(k)` be the sum of all integers in `[1,k]` that are not perfect squares. If

```text
m = floor(sqrt(k)),
```

then

```text
S(k) = k(k+1)/2 - m(m+1)(2m+1)/6.
```

The integer `k` belongs to OEIS A065992 if and only if `S(k)` is a perfect square.

## Repository contents

```text
.
├── data/
│   ├── b065992.txt
│   ├── campaign_hits_1.txt
│   ├── campaign_hits_2.txt
│   ├── checksums.sha256
│   └── segment_manifest.json
├── docs/
│   └── CAMPAIGN_METADATA.md
├── paper/
│   ├── A065992.tex
│   └── A065992.pdf
├── pari/
│   └── check_A065992.gp
├── scripts/
│   ├── audit_coverage.py
│   ├── P0_validation.py
│   ├── run_campaign_1.sh
│   ├── run_campaign_2.sh
│   └── run_validation.sh
├── src/
│   └── A065992_v5.c
├── CITATION.cff
├── LICENSE
└── README.md
```

## Main computational method

The implementation uses a strip-sieve representation

```text
k = m^2 + r,    0 <= r <= 2m,
```

where `m = floor(sqrt(k))`. The membership test is accelerated by:

1. an exact periodic admissibility mask of size `864 x 288`, derived from residues modulo `16` and `9`;
2. quadratic-residue filters modulo `5`, `7`, `11`, and `13`;
3. an exact integer-square test using `unsigned __int128` arithmetic for the surviving candidates.

Only about `1.66%` of candidates reach the integer square-root stage.

The production code is a single C17 source file parallelised with OpenMP:

```text
src/A065992_v5.c
```

The `v5` suffix is an internal code revision label and is independent of the manuscript version.

## Computational campaigns

The reported computation consists of two campaigns:

```text
Campaign 1: (2 * 10^12, 1 * 10^14]
Campaign 2: (1 * 10^14, 2 * 10^14]
```

The campaigns were run with 16 threads and `chunk_m = 10`. The selected campaign hit files are:

```text
data/campaign_hits_1.txt
data/campaign_hits_2.txt
```

The repository also includes:

```text
data/segment_manifest.json
data/checksums.sha256
docs/CAMPAIGN_METADATA.md
scripts/audit_coverage.py
```

These files support auditing of the segment coverage, checksums, and campaign metadata.

## Hardware and software environment

The computations reported in the paper were run on:

```text
CPU:    AMD Ryzen 9 7940HS, 8 cores / 16 threads
Memory: 64 GB DDR5
OS:     Linux Mint 22.3
Kernel: 6.14.0-37-generic
Compiler: GCC 13.3.0
Flags:  -O3 -march=znver4 -flto -fopenmp
```

The exact production build uses `-march=znver4`, which requires GCC 13 or newer. For portability, the code can also be built with a more generic architecture flag, for example:

```bash
gcc -O3 -march=x86-64-v3 -fopenmp -std=c17 -o A065992 src/A065992_v5.c
```

For the exact production configuration, use the build and run commands documented in `docs/CAMPAIGN_METADATA.md`.

## Validation

The results are validated through independent checks:

- PARI/GP verification of the known terms and the five new terms, using exact arbitrary-precision arithmetic;
- a Python oracle for small-range regression, independently confirming all terms below `10^8`;
- coverage auditing of the campaign segmentation;
- checksums for published campaign artifacts.

Run the validation driver with:

```bash
bash scripts/run_validation.sh
```

The PARI/GP checker is:

```text
pari/check_A065992.gp
```

The Python validation oracle is:

```text
scripts/P0_validation.py
```

## Data file

The extended OEIS-style b-file is:

```text
data/b065992.txt
```

It contains the known terms through `a(28)`.

## Reproducibility notes

The repository is intended to make the numerical results auditable and reproducible. The published logs are selected campaign and validation artifacts, not necessarily complete run-by-run logs of every local execution.

To reproduce or audit the computational coverage, use:

```bash
python3 scripts/audit_coverage.py
```

For exact command lines and campaign metadata, see:

```text
docs/CAMPAIGN_METADATA.md
```

## Paper

The accompanying manuscript is expected at:

```text
paper/A065992.tex
paper/A065992.pdf
```

The paper title is:

```text
Computational Extension of OEIS Sequence A065992:
Five New Terms a(24)--a(28) via a Strip-Sieve Algorithm
```

## Citation

Please cite the archived Zenodo release:

```text
Carlo Corti. A065992: Computational extension of OEIS sequence A065992 to n = 28.
GitHub repository and Zenodo archive, 2026.
DOI: https://doi.org/10.5281/zenodo.20269006
```

Repository URL:

```text
https://github.com/carcorti/A065992
```

Zenodo DOI:

```text
10.5281/zenodo.20269006
```

## License

According to the paper, the code and scripts are released under the MIT License, while the data files, campaign logs, segment manifest, and methodological documentation are released under Creative Commons Attribution 4.0 International (CC BY 4.0).

See `LICENSE` for the authoritative license text included in this repository.
