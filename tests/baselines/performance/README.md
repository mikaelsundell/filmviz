# Computer-matched Filmviz CPU performance baselines

Run `./test_benchmark.sh release` or `test_benchmark.bat Release` after building.
The runner compares with a baseline only when hardware, OS, compiler/configuration,
dependency versions, native-profile data, renderer policy and workload settings match. Changing
run count does not change compatibility. These are CPU measurements; GPU/render-
viewport performance is not covered by this benchmark protocol.

Use `--save-baseline` explicitly to create or replace the matching JSON. Review
and commit it to share the baseline. Normal tests and benchmark runs never
update it. `--max-regression 10` optionally fails when any measured median is
more than 10% slower; a missing matching baseline also fails that gate.

Baselines contain the hardware description, protocol/settings, source/binary
fingerprints and timing samples/statistics. They omit hostnames, serial numbers,
installation IDs, local paths and raw command logs. Full local reports and JUnit
files go under ignored `build.test-results/` by default. Keep the machine idle
and use a consistent power/thermal state when comparing performance.

Workloads: warm decoding of all native packages; pipeline initialization and
destruction; direct RGB-grid rendering; LUT generation; downstream grain-response
preparation; and native MTF filtering. Each receives one unmeasured warm-up.
Milliseconds include the exact boundaries documented by each measurement. The
first lifecycle/decode run is not a cold disk-load measurement. Version the C++
benchmark protocol when timing boundaries or fixtures change.

These performance baselines are separate from physical/visual validation and
from the historical CSV-era reference stamps under regression_set/.

The renderer-policy hash is part of baseline identity. Baselines recorded before
that field was introduced require an explicitly reviewed new measurement; they
are not silently matched to a potentially different calibration.
