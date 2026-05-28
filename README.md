# SEAL BFV NTT accumulation benchmark

This repository contains benchmark code and reproduction data for a BFV
`multiply_plain` accumulation workflow in Microsoft SEAL.

The benchmark uses only public `Evaluator` APIs:

- `Evaluator::transform_to_ntt_inplace`
- `Evaluator::multiply_plain_inplace`
- `Evaluator::add_inplace`
- `Evaluator::transform_from_ntt_inplace`

It is intended as a concrete example for discussing whether this workflow is an
intended and supported public-API pattern, and whether it is worth documenting
or adding as an example for repeated BFV `multiply_plain` accumulation
workloads.

## Workload

The target workload is:

```text
sum = 0
for plain in plaintext_list:
    for encrypted in ciphertext_list:
        sum += multiply_plain(encrypted, plain)
```

The baseline workflow lets each `multiply_plain` call perform the required NTT
work internally and accumulates products in coefficient form.

The NTT-domain accumulation workflow prepares plaintexts and ciphertexts in NTT
form once, multiplies and accumulates products in NTT form, and performs inverse
NTT once for the final sum.

```text
prepare:
  Evaluator::transform_to_ntt_inplace(plain, parms_id)
  Evaluator::transform_to_ntt_inplace(encrypted)

sum_ntt = unset

for each prepared pair:
  product_ntt = encrypted_ntt
  Evaluator::multiply_plain_inplace(product_ntt, plain_ntt)

  if sum_ntt is unset:
    sum_ntt = product_ntt
  else:
    Evaluator::add_inplace(sum_ntt, product_ntt)

finalize:
  Evaluator::transform_from_ntt_inplace(sum_ntt)
```

This is not a request to expose SEAL's internal `seal::util` helpers. Earlier
local prototypes used lower-level helpers to validate the idea, but the
benchmark in this repository uses public `Evaluator` APIs only.

## Main result

For a 512-product accumulation workload on SEAL v4.3.2, NTT-domain accumulation
gave 5.06x average speedup, or 80.2% average time reduction, across
`poly_modulus_degree = 4096, 8192, 16384`.

![NTT accumulation per-pair time](figures/ntt-accumulation-per-pair-us-seal-v4.3.2.svg)

The exact summary values are in
[figures/ntt-accumulation-summary-seal-v4.3.2.md](figures/ntt-accumulation-summary-seal-v4.3.2.md).

A staged summary is also provided for context. The final accumulation benchmark
is the main result; this chart combines different benchmark modes and should be
read as a progression, not as a single workload comparison.

![Prepared NTT reuse summary](figures/prepared-ntt-reuse-summary-seal-v4.3.2.svg)

## Version

The primary benchmark data in this repository was measured with the latest
official GitHub release as of May 28, 2026:

- Microsoft SEAL: v4.3.2
- SEAL commit: `e3476fad1d5bb5e5222c51a551b5a4d7e2cb4f91`
- API mode: public `Evaluator` APIs

Run environment details are recorded in each `env.json` file under `data/`.

The earlier SEAL v4.1.2 run is retained under version-suffixed `data/` and `figures/` paths for comparison, but the README and issue discussion use v4.3.2 as the primary result.

## Reproduction

The benchmark is intended to be run against a local Microsoft SEAL checkout or
installed SEAL package. This repository does not vendor SEAL.

Build the benchmark with CMake:

```bash
cmake -S benchmarks/multiply_plain/plaintext_term_demo \
      -B benchmarks/multiply_plain/plaintext_term_demo/build \
      -DSEAL_DIR=/path/to/SEAL/build/cmake
cmake --build benchmarks/multiply_plain/plaintext_term_demo/build -j
```

Run the prepared-NTT reuse cases:

```bash
SEAL_DIR=/path/to/SEAL/build/cmake bash scripts/run_prepared_plain_ntt_cases.sh
```

Run the NTT accumulation cases. The first command regenerates the `4096` and `8192` cases. The second command regenerates the slower `16384` case used in the main result.

```bash
SEAL_DIR=/path/to/SEAL/build/cmake bash scripts/run_ntt_accumulation_cases.sh
SEAL_DIR=/path/to/SEAL/build/cmake RUN_ID=manual-ntt-accumulation-16384 \
  bash scripts/run_ntt_accumulation_cases.sh 3 7 "" "" "16384"
```

Regenerate the summary figures after installing `matplotlib`:

```bash
python3 scripts/summarize_results.py \
  --input-set seal-v4.3.2 \
  --figure-suffix=-seal-v4.3.2 \
  --summary-md figures/ntt-accumulation-summary-seal-v4.3.2.md \
  --version-note "Microsoft SEAL v4.3.2 (official GitHub tag v4.3.2), public Evaluator API workflow."
```

## Repository layout

```text
.
|-- README.md
|-- LICENSE
|-- figures/
|   |-- ntt-accumulation-per-pair-us-seal-v4.3.2.svg
|   |-- prepared-ntt-reuse-summary-seal-v4.3.2.svg
|   |-- ntt-accumulation-summary-seal-v4.3.2.md
|   `-- ... older v4.1.2 figures retained with version suffixes
|-- data/
|   |-- prepared_plain_ntt/
|   |-- prepared_plain_cipher_ntt/
|   `-- ntt_accumulation/
|-- benchmarks/
|   `-- multiply_plain/
|       `-- plaintext_term_demo/
|           |-- CMakeLists.txt
|           `-- main.cpp
`-- scripts/
    |-- lib/bench_env.sh
    |-- run_prepared_plain_ntt_cases.sh
    |-- run_ntt_accumulation_cases.sh
    `-- summarize_results.py
```

## License

This benchmark repository is licensed under the MIT License. Microsoft SEAL is
not vendored here and remains under its own license.
