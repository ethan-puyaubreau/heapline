# heapline-report

```
heapline-report [--top N | --all] [--csv FILE] [--json FILE] RECORD_OR_DIR...
```

Reads the records given as files or found as `*.csv` files in directories,
and prints a summary of the job.

| Option | Effect |
|---|---|
| `--top N` | List the N ranks with the highest heap peak (10 by default) |
| `--all` | List every rank |
| `--csv FILE` | Also write all records, sorted by rank, to one CSV file. Write it outside the records directory, since every `.csv` file of that directory is read as a record |
| `--json FILE` | Also write the [figures of the job](#json-output) to a JSON file |
| `--version` | Print the version and exit |

Files that are not version 1 or 2 records, or that lack their values, are
reported on stderr and skipped. A process killed by a signal leaves the last
[snapshot](format.md#snapshots) of its record: a warning lists the ranks whose
figures come from a snapshot rather than from a record written at exit. An
empty or truncated file comes from a failed write, or from a kill between the
opening of the file and the write. Gaps in the rank numbers are reported as
missing ranks. Missing ranks are the gaps below the highest rank seen, so a
lost last rank cannot be detected. A warning names two files that hold the
same rank (for example stale records from an earlier run in the same
directory, or the record of a [wrapper process](mpi.md#wrapper-processes)
next to the program's), and lists the jobs when records come from several
Slurm jobs. The exit code is 1 when no record is valid or an error occurs, 0
otherwise.

## Reading the output

**Peak heap**: the highest peak and which rank reached it, when; the median
and the minimum over ranks; and the imbalance, the highest peak divided by the
mean peak. 1.00 means every rank peaked at the same level.

**Per node**: the number of ranks of each node and the sum of their `VmHWM`.
It is an upper bound of what the node needed at once, since ranks do not
always peak together, and it is the figure to compare with `--mem`, which
Slurm applies per node.

**Ranks by peak heap**: for each rank, the heap peak, its time, `VmHWM` and
the ratio of the two. A ratio well below 1 means that much of the resident
memory is not heap in use: libraries, stacks, shared memory and other regions
mapped with `mmap` (MPI libraries do this), or freed memory that the allocator
keeps. See [What "peak memory" means](peak-memory.md).

**Slurm**: how this compares with `sacct`.

## JSON output

`--json FILE` writes the figures of the job, in bytes and seconds, for a
script or a CI job. The figures of each rank are in the file of `--csv`.

```json
{
  "version": 1,
  "processes": 4,
  "missing_ranks": 0,
  "snapshots": 0,
  "skipped_files": 0,
  "longest_s": 12,
  "peak_heap": {
    "max_bytes": 419430400,
    "max_rank": 3,
    "max_time_s": 4.5,
    "median_bytes": 262144000,
    "min_bytes": 104857600,
    "imbalance": 1.6
  },
  "nodes": [
    {"host": "node-a", "processes": 2, "vmhwm_sum_bytes": 356515840},
    {"host": "node-b", "processes": 2, "vmhwm_sum_bytes": 817889280}
  ]
}
```

`missing_ranks` counts the gaps in the rank numbers, `snapshots` the processes
that left no record at exit, and `skipped_files` the files that are not valid
records. When one of them is not 0, the figures may be too low. `max_rank` is
-1 outside MPI. `vmhwm_sum_bytes` is `null` when the `VmHWM` of a rank of the
node is unknown. `version` changes when a field is renamed or removed.

To fail a job whose ranks are out of balance, or whose record is incomplete,
with [jq](https://jqlang.org):

```
heapline-report --json job.json records
jq -e '.missing_ranks + .snapshots + .skipped_files == 0
       and .peak_heap.imbalance <= 1.5' job.json
```

To fail a build when the heap peak of a program exceeds a budget, see
[heapline-gate](https://github.com/ethan-puyaubreau/heapline-gate).
