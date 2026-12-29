# Runtime profile boundary

Filmviz accepts a bundle containing `catalog.json` and versioned `.fvprofile`
assets. No source measurement checkout is needed to configure, build, test or
run the application. Package generation is an external producer responsibility.

The installer validates the catalogue, payload digests, format and stock IDs
with the native reader before replacing the runtime directory, and installs the
producer's `SKILL.md` (how to read the profiles) next to `catalog.json`. The
consumer keeps only its stock selectors (identifiers and OFX selector indices);
every stock is prepared by the same rules, and a stock without a selector is
listed for inspection only.

The runtime prepares uniform spectral tables and characteristic-segment indices
once at initialization. CPU/GPU consumers share the resulting tables. Native
interpolation remains the same-data reference. No stock CSV fallback exists.

Source PDFs, extracted JSON, traces, research galleries and forensic reviews
are not distributed in this repository. Runtime package metadata contains only
the identity, variant/quantity conventions and numerical fields the consumer
needs. Keep copyright/licence notices for distributed resources intact.

Tests build synthetic malformed and round-trip package fixtures locally and
exercise the actual C++ reader. Runtime stock tests use the shipped packages.
Benchmark baselines are explicitly saved per computer/workload; normal test or
package-install commands do not update them.
