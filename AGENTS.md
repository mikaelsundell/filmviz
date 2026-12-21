# FilmViz agent entry point

FilmViz is the consumer of prebuilt `.fvprofile` runtime packages. Source-data
production and forensic research are outside this repository. Do not add a
source-checkout dependency, source PDFs, extracted datasets, research reports,
or machine-specific filesystem paths to public resources or documentation.

Read the relevant repository skill before work:

- Core/build/API work: `skills/develop-filmviz/SKILL.md`.
- Runtime package integration: `skills/import-film-profiles/SKILL.md`.
- Image/host controls: `skills/edit-filmviz-effects/SKILL.md`.

Before spectral changes, read the development references for architecture,
calibration and project ownership. Preserve the Status-M/spectral-coordinate
boundary, measured values and existing backend tolerances. The preview remains
a direct Rec.709/Gamma 2.4 conversion without an ACES RRT/ODT.

Use `sources/{app,core,color,film,effects,image}` and preserve their class
boundaries. Python and OFX remain thin adapters. The dynamic runtime inventory
is shared by CLI, Python and OFX; do not add a second compiled stock catalogue.

Builds, tests, benchmarks, package validation and gallery generation must work
without any companion source repository. Synthetic format fixtures belong in
`tests/`; published runtime assets and images stay under `resources/` and
`gallery/`. Temporary output belongs in ignored `working/`.

First-party C++/Objective-C++ files use the StageViz-style three-line banner:
SPDX identifier, original copyright year range/author, then the FilmViz GitHub
URL. Headers also use Doxygen `/** ... */` comments with `@file`/`@brief`
file descriptions and `@class`/`@brief` class descriptions. Document public API
contracts where units, colour coordinates, ownership or failure behavior matter;
preserve the technical qualifications in existing comments. Preserve third-party
licences and copyright notices.
