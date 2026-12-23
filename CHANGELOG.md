# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

## [0.7.0] - 2026-12-23

### Added

- `heapline-report --json FILE` writes the figures of the job as JSON: the
  heap peaks and their imbalance, the sum of `VmHWM` per node, and the number
  of missing ranks, snapshots and skipped files.

## [0.6.0] - 2026-12-02

### Added

- A case study page measures miniAMR, LULESH and CloverLeaf under heapline,
  built with Spack, and checks the figures against GNU time and miniAMR's own
  count.
- A process killed before its exit, by the OOM killer or any other SIGKILL,
  leaves a record. With `HEAPLINE_OUTPUT` set, heapline rewrites the record
  once the heap peak reaches 16 MiB, then each time the peak grows by 1/64,
  about 700 times at most up to 1 TiB. The record written at exit replaces
  the last snapshot. `HEAPLINE_SNAPSHOT=0` turns snapshots off.
- `heapline-report` warns about the ranks whose record is a snapshot rather
  than a record written at exit.
- Tests `killed_snapshot_on`, `killed_snapshot_off`, `snapshot_errno`,
  `snapshot_fd` and `report_snapshot`. `tsan_stress` takes snapshots from the
  start.

### Changed

- **Breaking:** records are in format version 2, which adds the `complete`
  column: 1 for a record written at exit, 0 for a snapshot. Tools that only
  accept version 1 refuse them. `heapline-report` reads both versions and
  writes version 2 with `--csv`.
- The limitations page says that only `vmhwm_bytes` tells the footprint of a
  program that takes most of its memory outside malloc, as GCC does.

## [0.5.0] - 2026-10-17

### Added

- Tests `alloc_functions`, which checks each allocation function on its own
  with exact counts and byte changes, and `tsan_stress`.
- The `HEAPLINE_ENABLE_TSAN` option builds `tsan_stress`, which stresses the
  counters from many threads, with snapshots and forks, under
  ThreadSanitizer. The library is built into the test with its entry points
  renamed, since TSan cannot check it while it replaces malloc. It is off by
  default.
- CI runs `tsan_stress`, and runs the tests under the undefined behavior
  sanitizer.
- Each release offers an archive for Linux aarch64 next to the x86_64 one.
  It is also built on Rocky Linux 8 and needs nothing newer than glibc 2.17.
- Each release offers an RPM and a Debian package for x86_64 and aarch64,
  each with its `.sha256` file. They hold the files of the archive and
  install `libheapline.so` in the default search path of the dynamic linker,
  so `LD_PRELOAD=libheapline.so` works without a path. CI installs, runs and
  removes the RPM on Rocky Linux 8 and 9 and the Debian package on Debian 12
  and Ubuntu 22.04, on both architectures.
- `heapline-report` has a manual page, installed in `share/man/man1`.
- Tests `report_pie` and `man_page`.

### Changed

- `heapline-report` is a position independent executable, so address space
  layout randomization now moves its code and data too.
- The binaries of the release archives are stripped.

## [0.4.1] - 2026-10-11

### Added

- Tests `library_dependencies`, `peak_threads_bound` and
  `peak_threads_monotonic`.
- The `HEAPLINE_STATIC_RUNTIME` option links `heapline-report` with libstdc++
  and libgcc statically. It is off by default, and the release archive turns
  it on.

### Changed

- The tutorial is split: an introductory tutorial for one program, without
  MPI, and a separate tutorial for MPI jobs.
- The release archive is built on Rocky Linux 8 and checked in CI:
  `libheapline.so` needs only the C library and nothing newer than glibc 2.17,
  so it loads on RHEL, Rocky and Alma 8 and later. Earlier archives, built on
  Ubuntu 24.04, need glibc 2.34 (0.1.0 and 0.2.0) or glibc 2.38 (0.3.0 and
  0.4.0) and libstdc++; on older systems build those versions from source.
- The library is compiled without exceptions and run-time type information
  and no longer depends on libstdc++ or libgcc_s.

### Fixed

- `heapline_get_stats` no longer reports a lower peak than on a previous call.
- The time of the heap peak is no longer moved when a thread publishes bytes
  it had held back.

## [0.4.0] - 2026-10-10

### Added

- `malloc_churn` options for the size range and a resident block, a Python
  workload, and `run_overhead.sh` for any command. The benchmark workflow
  measures five scenarios and the performance page plots each one.

### Changed

- On the `resident-4t` benchmark, four threads went from about 340% to about
  20% of overhead, and on `churn-4t`, where the heap is small, from about 365%
  to about 170%.
- Each thread counts its allocations in its own counters and publishes its
  bytes in batches, so threads no longer contend for the shared counters.
  When several threads allocate or release memory, the heap peak may differ
  from the true peak by up to (ceil(log2 N) + 1)/8192 of it for N threads
  (0.037% with 4 threads, 0.085% with 64); it stays exact as long as only one
  thread has allocated or released memory. In both cases, blocks that other
  threads are allocating or releasing at that instant may be missing. The
  other counters stay exact, threads still running at exit included. Folding
  in the bytes that a thread held back does not move the time of the peak, and
  the peak is never below the live bytes.
- `heapline_get_stats` takes a mutex, so it must not be called from a signal
  handler or a fork handler.
- heapline must be loaded at startup with `LD_PRELOAD`; loading it with
  `dlopen` is not supported.
- The library links with the threads library.

## [0.3.0] - 2026-10-10

### Added

- The record written to `HEAPLINE_OUTPUT` holds the MPI rank, the host, the
  Slurm job id, the time of the heap peak and the peak resident set size
  (`VmHWM`) of the process. The rank is read from `OMPI_COMM_WORLD_RANK`,
  `PMIX_RANK`, `PMI_RANK`, `MV2_COMM_WORLD_RANK`, then `SLURM_PROCID`, so
  ranks started by `mpirun` inside a Slurm allocation get their MPI rank.
- `%r` and `%h` in `HEAPLINE_OUTPUT` expand to the rank and the host name.
- `heapline-report` summarizes the records of a job: peak heap per rank and
  its time, median, minimum and imbalance, and the sum of `VmHWM` per node.
- `heapline-report` options `--top N`, `--all`, `--csv FILE` and `--version`.
  It warns about records that share a rank and about records from several
  Slurm jobs.
- `HEAPLINE_ENABLE_EXAMPLES` option, which builds the MPI program
  `examples/mpi_imbalance.cpp`, whose ranks allocate unevenly.
- `HEAPLINE_ENABLE_BENCH` option, which builds the `bench/malloc_churn.cpp`
  benchmark, and `bench/run_overhead.sh`, which measures the overhead of
  heapline on it.
- Documentation site with a tutorial, an MPI guide, the output format and a
  performance history: <https://ethan-puyaubreau.github.io/heapline/>

### Changed

- **Breaking:** `HEAPLINE_OUTPUT` now receives a versioned CSV record instead
  of the one-line summary, which always goes to stderr. Scripts that read the
  summary from the file should read stderr or the CSV columns instead.

## [0.2.0] - 2026-09-27

### Added

- `HEAPLINE_OUTPUT` writes the summary to a file instead of stderr. `%p` in the
  name is replaced with the process id, so each MPI rank gets its own file.
- `memalign`, `valloc` and `pvalloc` are intercepted. Releasing their blocks no
  longer lowers the live byte count below what is actually allocated.

## [0.1.0] - 2026-09-25

### Added

- `LD_PRELOAD` interception of `malloc`, `calloc`, `realloc`, `free`,
  `posix_memalign` and `aligned_alloc`.
- Allocation and release counts, live bytes and peak bytes, with block sizes
  read from `malloc_usable_size`.
- Summary printed to stderr at exit.
- `heapline_get_stats`, declared in `include/heapline.h`, to read the counters
  at runtime.
- CI on GCC and Clang with a clang-format check, and release archives built on
  version tags.

[Unreleased]: https://github.com/ethan-puyaubreau/heapline/compare/v0.7.0...HEAD
[0.7.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.4.1...v0.5.0
[0.4.1]: https://github.com/ethan-puyaubreau/heapline/compare/v0.4.0...v0.4.1
[0.4.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/ethan-puyaubreau/heapline/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/ethan-puyaubreau/heapline/releases/tag/v0.1.0
