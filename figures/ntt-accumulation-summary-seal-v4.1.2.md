# NTT accumulation summary

> Version checked: Microsoft SEAL v4.1.2 (official GitHub tag v4.1.2), public Evaluator API workflow.

## NTT-domain accumulation

| poly_modulus_degree | list sizes | baseline per pair | NTT accumulation per pair | speedup | reduction |
| ---: | :--- | ---: | ---: | ---: | ---: |
| 4096 | 16 x 32 | 206.827 us | 42.027 us | 4.92x | 79.7% |
| 4096 | 32 x 16 | 204.643 us | 41.335 us | 4.95x | 79.8% |
| 8192 | 16 x 32 | 913.736 us | 166.720 us | 5.48x | 81.8% |
| 8192 | 32 x 16 | 904.994 us | 171.894 us | 5.26x | 81.0% |
| 16384 | 16 x 32 | 3879.191 us | 736.723 us | 5.27x | 81.0% |
| 16384 | 32 x 16 | 3877.086 us | 783.649 us | 4.95x | 79.8% |

## Aggregate summary

- Average speedup: 5.14x
- Average reduction: 80.5%

## Staged reduction summary

| mode | median reduction |
| :--- | ---: |
| prepared plaintext NTT | 1.3% |
| prepared plain + cipher NTT | 50.7% |
| NTT-domain accumulation | 80.4% |
