# NTT accumulation summary

> Version checked: Microsoft SEAL v4.3.2 (official GitHub tag v4.3.2), public Evaluator API workflow.

## NTT-domain accumulation

| poly_modulus_degree | list sizes | baseline per pair | NTT accumulation per pair | speedup | reduction |
| ---: | :--- | ---: | ---: | ---: | ---: |
| 4096 | 16 x 32 | 204.245 us | 42.076 us | 4.85x | 79.4% |
| 4096 | 32 x 16 | 200.490 us | 41.047 us | 4.88x | 79.5% |
| 8192 | 16 x 32 | 889.304 us | 174.549 us | 5.09x | 80.4% |
| 8192 | 32 x 16 | 900.345 us | 172.040 us | 5.23x | 80.9% |
| 16384 | 16 x 32 | 3816.777 us | 750.976 us | 5.08x | 80.3% |
| 16384 | 32 x 16 | 3829.878 us | 735.270 us | 5.21x | 80.8% |

## Aggregate summary

- Average speedup: 5.06x
- Average reduction: 80.2%

## Staged reduction summary

| mode | median reduction |
| :--- | ---: |
| prepared plaintext NTT | 1.3% |
| prepared plain + cipher NTT | 50.8% |
| NTT-domain accumulation | 80.3% |
