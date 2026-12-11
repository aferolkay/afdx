# AFDX statistics

`AutoNetwork.statistics` owns the AFDX results for one simulation run. Each
measurement uses OMNeT++ signals and dynamic `@statisticTemplate` recorders.
The collector is passive: it schedules no events, draws no random numbers, and
never changes a frame. It replaces the process-wide `NetworkStatistics` singleton
and its manually allocated output vectors.

## Reading results

Open the `.vec` and `.sca` files in the OMNeT++ Analysis editor. Select module
`AutoNetwork.statistics`. All raw AFDX vectors are enabled by default. Latency
statistics also have a `:stats` summary containing count, mean, minimum, maximum,
standard deviation, sum and sum of squares. Drop statistics have a `:count`
scalar; an active VL with no drops has count zero.

For example:

- `endToEndLatency[vl=0x1000]:vector`: every received frame on that VL,
  pooling all receivers.
- `endToEndLatency[vl=0x1000,receiver=19]:stats`: latency summary at ES 19.
- `switchQueueingTime[switch=0,port=23,vl=0x1000]:vector`: wait at that
  switch's output queue, including frames sent immediately with zero wait.
- `queueLengthBits[switch=0,port=23]:timeavg`: time-weighted occupancy in bits.

Dimensions are also saved as result attributes (`vl`, `switch`, `port`,
`receiver`), together with `metric` and the unit. VLs use hexadecimal with an
explicit `0x` prefix; switch, port and receiver indexes are decimal. In the
Analysis editor, display/filter these attributes to compare the same VL at
different locations. Do not combine a pooled series and its detailed series in
the same average or count: they contain overlapping observations.

To get a CSV table without the GUI:

```sh
python3 scripts/summarize_statistics.py 'simulations/results/bag-drift-check/BagDriftCheck-#0.sca'
python3 scripts/summarize_statistics.py 'simulations/results/bag-drift-check/BagDriftCheck-#0.sca' \
    --metric endToEndLatency --vl 0x1000 > /tmp/vl1000-latency.csv
```

The CSV has separate columns for metric, VL, switch, port, receiver and summary
values. Time values are in seconds and queue/credit values in bits. The existing
clock/BAG inspection scripts accept both the new results and legacy vector names,
so before/after files can be compared without rewriting old results.

## Human-readable terminal report

Give the report script a directory containing result files:

```sh
python3 scripts/report_statistics.py simulations/results/auto-network
```

It prints each run separately, followed by:

- A profile for every VL: generated AFDX frames, source end systems when their
  recorded parameters are available, queue/policing drop totals, BAG wait,
  end-system and scheduling latency, observed Switch A locations, per-switch
  queueing and drops, token credit/deficit summaries, and receiver-specific and
  pooled end-to-end latency.
- A profile for every switch: pooled output-queue wait and one row per observed
  port showing minimum, time-average and maximum queue occupancy in bits,
  queue observations, and minimum/average/maximum queueing time. Explicitly
  recorded unused ports remain visible with zero occupancy.

Latencies default to microseconds. Tables include sample counts and latency
standard deviations. Credit tables show minimum, event-sample mean, maximum
and last recorded value. They summarize observations rather than dumping every
raw vector sample. Colors are enabled only on a terminal by default; redirected
output is plain text. The `NO_COLOR` environment variable disables automatic
color, and `--color always`/`--color never` explicitly controls it.

Useful commands:

```sh
# One VL, latency values in milliseconds.
python3 scripts/report_statistics.py simulations/results/auto-network \
    --section vl --vl 0x1000 --time-unit ms

# One switch, all its ports. Switch indexes are decimal; VL IDs are hexadecimal.
python3 scripts/report_statistics.py simulations/results/auto-network \
    --section switch --switch 0

# Read nested result folders, select run IDs by substring, and save plain text.
python3 scripts/report_statistics.py simulations/results --recursive \
    --run BagDriftCheck --color never > /tmp/afdx-report.txt
```

`--vl` and `--switch` can be repeated. `--vl` filters VL profiles; switch-wide
summaries still cover all VLs. `--switch` limits the displayed switch rows and
switch profiles. Multiple runs are never averaged together. Files are joined
by their embedded run ID, not just their filename. Copies of the same result
in multiple input files cause an error instead of being double-counted.

The script supports the refactored collector's **text** `.sca` and `.vec`
formats. It does not read binary SQLite result files or pre-refactor statistic
names. A `.vci` index is not required or read, since it adds no measurements.
Scalar-only and vector-only directories work with these limitations:

- Scalar summaries take precedence; vectors are streamed to fill missing values
  without retaining all samples in memory.
- `n/a` means unavailable, and is distinct from a recorded zero. Missing
  switch-specific drops are treated as zero only when the recorded VL-wide
  drop count is zero. Otherwise only explicitly recorded locations are counted.
- Occupancy time averages come from `.sca`. The script does not guess when the
  simulation ended from a vector's last sample. Without vectors, occupancy minima
  and credit sample means/last values may be unavailable.
- Vector fallbacks describe the samples actually present, which may be a filtered
  subset. A warning is shown when scalar and vector counts disagree.
- Observed Switch A locations establish where a VL was measured, including
  rejection points; they do not reconstruct an ordered route or B-side traversal.
  Output-queue observations count queue visits, including multicast copies,
  and pooled receiver counts count deliveries rather than unique source frames.

For future edits, `scripts/statistics_report.py` contains the loader and small
summary data classes. `scripts/report_statistics.py` contains argument handling
and separate functions for rendering VL, receiver, token and switch tables.
Both use only the Python standard library (Python 3.10 or newer). Counts cover
the recorded interval; configured warmup periods or recording filters can exclude
frames. Run their focused tests with:

```sh
python3 -m unittest discover -s tests -p 'test_statistics_report.py'
```

## Measurements and coverage

| Metric | Dimensions / scope | Meaning and summary |
| --- | --- | --- |
| `sourceCreationTime` | VL | Creation time of the newly marshalled AFDX frame; vector and generated-frame count |
| `bagWaitTime` | VL | Simulation time from regulator entry to release; vector and latency summary |
| `endSystemLatency` | VL; MAC A only | AFDX frame creation to start of Ethernet transmission; vector and latency summary |
| `schedulingLatency` | VL; MAC A only | Regulator release to start of Ethernet transmission; excludes BAG wait |
| `endToEndLatency` | VL, and VL + receiver | AFDX frame creation to sink reception; pooled and receiver-specific latency summaries |
| `switchQueueingTime` | Switch; switch + VL; switch + port; switch + port + VL | Output queue wait, with zero for immediate sends; vector and latency summary |
| `queueLengthBits` | Switch + port | Waiting frame bits, excluding a frame already handed to the MAC; vector, time average, maximum |
| `queueDrops` | VL, and switch + port + VL | One sample of value 1 per queue-capacity drop; vector and count |
| `policingDrops` | VL, and switch + VL | One sample of value 1 per insufficient-credit drop; vector and count |
| `tokenCredit` | Switch + VL | Actual credit after replenishment and after a successful debit; vector, minimum, maximum |
| `tokenDeficit` | Switch + VL | Required bits minus available credit at a policing drop; positive vector, minimum, maximum |

The switch measurements continue to cover **network A only**, matching master.
MAC latency continues to cover **MAC A only**; B-only traffic still has source,
BAG and reception measurements. Enabling B-side recording or changing the
queueinglib sink's `totalQueueingTime` definition is outside this refactor.
`totalQueueingTime` continues to include the same Switch A queue waits as before.

Latency is measured in global **simulation time**, regardless of local clock
drift. Transmission timestamps refer to the start of transmission, not last-bit
departure. Creation-based measurements start at AFDX marshalling; they do not
include the original subsystem message's source/channel/marshalling delay. These
are the existing definitions, now made explicit in the names/documentation.

Results are registered as a dimension combination becomes active. A nonexistent
latency vector means no observation was recorded; it does not mean zero latency.
Queue occupancy is registered for every Switch A output port at initialization.
Token-credit samples are event observations of separate token buckets; they are
not a continuous switch-wide credit balance.

## Recording configuration

OMNeT++ provides independent switches for entire statistics and individual
recording modes. Put specific INI settings **before** a broad matching setting:
OMNeT++ uses the first match. For example, to keep summaries without AFDX vectors:

```ini
**.statistics.*.result-recording-modes = default,-vector
```

To disable only switch queueing-time results:

```ini
**.statistics.switchQueueingTime*.statistic-recording = false
```

`vector-recording = true` permits vectors but does not enable optional `vector?`
recorders. The AFDX templates deliberately use mandatory `vector`, so the supplied
inspection scripts work with the supplied configuration. Existing queueinglib
and INET result settings are unchanged. Native recorders apply OMNeT++'s
`warmup-period` filtering. Summary collection adds recording overhead; disable
unneeded modes for large runs.

## Migration from master

All actively recorded master measurements retain their aggregation dimensions:

| Old vector name | New vector base name (append `:vector`) |
| --- | --- |
| `TrafficSource_VL1000` | `sourceCreationTime[vl=0x1000]` |
| `ESBagLatency_VL1000` | `bagWaitTime[vl=0x1000]` |
| `ESTotalLatency_VL1000` | `endSystemLatency[vl=0x1000]` |
| `ESSchedulingLatency_VL1000` | `schedulingLatency[vl=0x1000]` |
| `E2ELatency_VL1000` | `endToEndLatency[vl=0x1000]` |
| `LatencyAt#ES19_VL1000` | `endToEndLatency[vl=0x1000,receiver=19]` |
| `SWQueueingTime_SW0` | `switchQueueingTime[switch=0]` |
| `SWQueueingTime#SW0_VL1000` | `switchQueueingTime[switch=0,vl=0x1000]` |
| `SWQueueingTime#Port23_SW0` | `switchQueueingTime[switch=0,port=23]` |
| `SWQueueingTime#Port23#SW0_VL1000` | `switchQueueingTime[switch=0,port=23,vl=0x1000]` |
| `SWQueueLength#Port23_SW0` | `queueLengthBits[switch=0,port=23]` |
| `DroppedFrameQueue_VL1000` | `queueDrops[vl=0x1000]` |
| `DroppedFrameTraffPol_VL1000` | `policingDrops[vl=0x1000]` |
| `TokenBucketCredit#SW0_VL1000` | `tokenCredit[switch=0,vl=0x1000]` plus `tokenDeficit` at rejection |

Intentional recording corrections:

1. Queue drops record value 1 with their actual switch/port location. Master calls
   `txQueue.getIndex()` on a scalar submodule; OMNeT++ 6.4 aborts at the first
   capacity drop. This logging error is fixed without changing queue admission.
2. Policing drops record value 1, with the switch index in the dimensions rather
   than the sample value. A drop at switch 0 can no longer look like zero drops.
3. Master briefly records `credit - required` as a negative bucket credit, then
   repeats the actual credit. The bucket never has that negative balance. The
   new `tokenCredit` keeps actual pre-/post-debit observations; `tokenDeficit`
   preserves the rejected frame's missing bits as a separate positive measurement.
4. Occupancy starts at zero at simulation time zero, allowing a meaningful time
   average from the start of the run. All subsequent legacy occupancy samples,
   including immediate-send samples, are retained.

Unused enum entries and unused switch-wide occupancy counters were removed.
They never produced samples; there is no lost switch-wide occupancy measurement.
The collector no longer preallocates all VL/receiver/switch combinations on every
frame, and its maps and recorder metadata belong to the simulation instance.

## Verification

Build a separate master checkout and this branch using the same OMNeT++ and INET
versions. Source OMNeT++'s `setenv` and run:

```sh
python3 tests/statistics_regression.py --baseline-root /path/to/built-master
```

The integration check compares every legacy vector observation and event/RNG
fingerprints for clock, BAG, random drift, switch drift, forced policing drops and
B-only scenarios. It also recalculates summaries/time averages from raw vectors,
checks that detailed drop locations add up to the VL totals, exercises saturated
queues with recording enabled/disabled, and runs two identical seeded simulations
in one process to detect retained collector state. Saturation cannot be compared
to unmodified master past its first drop because of the logging exception above.

To compare two existing files directly:

```sh
python3 scripts/compare_statistics.py MASTER.vec REFACTORED.vec
```

That comparison permits only the documented sample corrections. Integration logs
use a dummy expected fingerprint to ask OMNeT++ to print the calculated one;
`Fingerprint mismatch` in those test logs is intentional. The test then compares
the actual fingerprints from both versions.
