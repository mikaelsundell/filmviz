# Technical presentations

The three decks cover the installed Filmviz pipeline and profile inventory.
The PDFs are intended for reading. The PowerPoint files retain editable slides,
charts and speaker notes.

| Presentation | PDF | Editable PowerPoint |
| --- | --- | --- |
| Technical walkthrough | [Download PDF](01-filmviz-technical-walkthrough.pdf?raw=true) | [Download PowerPoint](01-filmviz-technical-walkthrough.pptx?raw=true) |
| Stocks, data and the OFX fast path | [Download PDF](02-filmviz-stocks-and-ofx-performance.pdf?raw=true) | [Download PowerPoint](02-filmviz-stocks-and-ofx-performance.pptx?raw=true) |
| How film stocks differ | [Download PDF](03-filmviz-stock-data-and-math.pdf?raw=true) | [Download PowerPoint](03-filmviz-stock-data-and-math.pptx?raw=true) |

## Content and evidence

- **Technical walkthrough** covers exposure, characteristic curves, density
  calibration, print viewing and ADX negative output.
- **Stocks, data and the OFX fast path** covers the 54 stock packages,
  64 selectable developments, the Metal and OpenCL routes and split-cache design.
- **How film stocks differ** uses the installed profiles to compare spectral
  sensitivity, dye density and characteristic curves, and explains how those
  measurements enter the renderer.

The performance charts retain the 23 December 2026 measurements on an Apple M1
iMac. The timing slides mark the snapshot, which predates the current 2383
calibration and inventory. The charts report backend workloads.
See the [OFX performance notes](../../ofx/PERFORMANCE.md) and
[pipeline guide](../../skills/develop-filmviz/references/pipeline-learning-prompt.md).
