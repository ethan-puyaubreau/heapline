# Showcase: three memory layouts of one n-body kernel

A short example of what heapline answers when two programs hold the same data
laid out differently: does the layout change the heap, and by how much?

The program is a small n-body benchmark that stores 4 million particles of 14
doubles (112 B each) as an array of structures (AoS), a structure of arrays
(SoA) or an array of small structures of arrays (AoSoA, tiles of 8). Each
layout runs in its own process, so heapline sees one layout at a time. The
benchmark is proposed in a
[pull request to data-oriented-solver](https://github.com/archsys-solvers/data-oriented-solver/pull/4),
a C++17 framework that compares the same three layouts on other kernels.
For the AoS layout:

```
HEAPLINE_OUTPUT=aos.csv LD_PRELOAD=$PWD/libheapline.so \
    ./nbody_benchmark --layout aos --kernel integrate --n 4000000 --reps 1
```

Peak heap, measured on Linux with heapline 0.6.0:

| Layout | Peak heap | Allocations |
|---|---|---|
| AoS | 448.1 MB | 4 |
| SoA | 448.1 MB | 17 |
| AoSoA | 448.1 MB | 5 |
| SoA, cold fields left out | 320.1 MB | 13 |
| AoSoA, cold fields left out | 320.1 MB | 4 |

What it shows:

- The three layouts reach the same peak, within 0.02% of 112 B per particle
  (448 000 000 B). The layout changes how the memory is read, not how much of
  it there is.
- SoA makes 13 more allocations than AoS: one array per field instead of one
  block. The count tells you how the data is split without reading the code.
- Four fields of each particle are never read by any kernel. SoA and AoSoA can
  leave them out, which brings the peak to 320.1 MB, 29% less. AoS cannot,
  because they sit inside every struct.

The peaks sit 82 to 106 KB above the 448 000 000 B the particles need:
heapline counts usable sizes, which are rounded up, and the program makes a few
other small allocations.

heapline says nothing about speed. The effect of the layout on run time and on
cache misses is measured with `perf` and a cache simulator, not here.
