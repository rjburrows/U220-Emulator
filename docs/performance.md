# U-220 local performance comparison

These measurements compare the published 0.0.44 source (7c7867c) with the development build preceding 0.0.44 Revision 2 on the same Apple silicon Mac. Both were universal Release builds using JUCE 8.0.15 and firmware 1.02. The historical checkout used the same test harness. This is a sequential processor benchmark, not a Logic Pro track limit.

## Four-note piano at 48 kHz and 256 samples

Each value is the median of three runs. CPU is process CPU time divided by the duration of audio rendered. 100% represents one CPU core. Memory is the total resident process size, including the harness, shared data and earlier allocations. Each timing window covered 31 buffers.

| Instances | Published CPU | Local CPU | Published MiB | Local MiB | Local late buffers |
|---|---:|---:|---:|---:|---:|
| 1 | 6.5% | 6.6% | 28.4 | 29.0 | 0 |
| 4 | 30.4% | 26.0% | 36.1 | 36.6 | 0 |
| 8 | 61.6% | 53.1% | 41.5 | 40.8 | 0 |
| 16 | 118.9% | 100.9% | 50.0 | 49.8 | 18 |

Some individual trials missed deadlines even at four and eight instances. Start at 256 samples, check the actual project and increase the buffer or freeze tracks if necessary.

## Interpretation

All 68 cases had matching block counts and peak levels. The median relative CPU change was −6.1% and the largest increase in median resident size was 0.59 MiB. Short runs varied substantially. Do not interpret this as a guaranteed speedup or proof of audio equivalence.

Two cases need watching. At 44.1 kHz and 128 samples, one instance used 6.5% of a core versus 5.7% previously, a 14% relative increase. The ranges overlapped and neither build missed a deadline there. At 44.1 kHz and 64 samples, eight instances had a median of two late buffers versus zero previously. Both builds missed deadlines in individual trials. Retest these configurations on the final candidate.

The runs cover 1, 4, 8 and 16 instances at 44.1, 48 and 96 kHz and buffer sizes of 64, 128, 256 and 512 samples. Additional 48 kHz cases cover idle, dense notes, rhythm, open editor objects and factory P-38. The editor case excludes real host drawing. These workloads do not independently isolate every effect or guarantee a specific active voice count. One extra pair that overlapped compilation was excluded from both sides. See [reproduction steps](testing.md#repeatable-performance-and-stability-checks).
