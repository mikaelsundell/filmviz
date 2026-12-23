# Technical presentations

Three decks explain Filmviz end to end. Read them in order; each assumes the
one before.

| Part | Deck | Covers |
| --- | --- | --- |
| One | [Technical walkthrough](#technical-walkthrough) | The spectral model stage by stage |
| Two | [Stocks, data and the OFX fast path](#stocks-data-and-the-ofx-fast-path) | Exact cost, split-cache tables, the Resolve plug-in on Metal and OpenCL |
| Three | [How film stocks differ](#how-film-stocks-differ) | Each stock's data, the maths applied to it, and its rendering cost |

## Technical walkthrough

Read the 19-slide Filmviz technical walkthrough or download its editable source:

| Format | Use |
| --- | --- |
| [PDF](filmviz-technical-walkthrough.pdf) | Read in a browser or PDF viewer |
| [PowerPoint](filmviz-technical-walkthrough.pptx?raw=true) | Present or edit the slides and speaker notes |

The walkthrough explains the spectral pipeline and its mathematics, including
RGB reconstruction, film exposure, densitometric calibration, spectral dye
synthesis, printing and viewing. Use it for presentations or a guided study of
the implementation.

The profile-preparation slide describes the current `.fvprofile` package boundary:
an external producer supplies packages, and Filmviz installs and prepares them
for rendering. The deck uses Filmviz's logo, dark navy backgrounds and teal/amber
accents, with clickable GitHub links on the cover and shared content-slide footer.
Technical content, editable diagrams and speaker notes are retained. Inventory
counts describe this snapshot and can change.

For current implementation details and model qualifications, consult the
[project documentation](../../README.md#production-pipeline) and the
[pipeline learning guide](../../skills/develop-filmviz/references/pipeline-learning-prompt.md).

## Stocks, data and the OFX fast path

[PowerPoint](filmviz-stocks-and-ofx-performance.pptx?raw=true): a 15-slide
companion deck in the same style. It covers what each film stock package
carries, the rendering routes for negatives, reversals and monochrome stocks,
why the Kodak 2393 and 5386 prints need a second calibration solve, and how the
OFX plug-in's split-cache tables reach real-time 1080p rendering on Metal and
speed up OpenCL, while regression tests pin the exact model. Timings were
measured on an Apple M1 iMac and describe this snapshot. There is no PDF export
of this deck yet.

## How film stocks differ

[PowerPoint](filmviz-stock-data-and-math.pptx?raw=true): an 18-slide deck in the
same style. It charts real package data (Vision3 500T sensitivity and dye
density, negative and 2383 characteristic curves, 2383 against 2393 print dyes),
describes the `.fvprofile` format and its series, writes out the pipeline maths
(rgb2spec spectrum, exposure integrals, characteristic curves, bounded Status-M
calibration, print exposure and viewing), and measures what each kind of stock
costs: exact and split-cache frame times per route, and the cold first frame
after selecting a stock. Timings were measured on an Apple M1 iMac and describe
this snapshot. There is no PDF export of this deck yet.
