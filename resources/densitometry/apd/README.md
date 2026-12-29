# Academy Printing Density reference tables

Filmviz uses the official SMPTE ST 2065-2:2020 spectral responsivities for
its ADX output. The accompanying influx spectrum is retained as a reference.

| File | SMPTE source | Content |
| --- | --- | --- |
| `st2065-2a-2020.json` | `st2065-2a-2020.csv` | Red, green and blue spectral responsivities |
| `st2065-2b-2020.json` | `st2065-2b-2020.csv` | Relative influx power, normalized to 1 at 560 nm |

The JSON transcriptions preserve all 186 numeric rows at 2 nm intervals
from 360 to 730 nm. The files record the original CSV filenames and SHA-256
checksums. Only the tabular representation has changed. [SMPTE companion
archive](https://pub.smpte.org/pub/st2065-2/st2065-2-2020.zip) ·
[SMPTE ST 2065-2:2020](https://pub.smpte.org/latest/st2065-2/st2065-2-2020.pdf)

The previous resource came from the R package `colorSpec::scanner.ACES`.
Comparing it with the companion table confirmed that the historical export
preserved the response shapes after independent channel normalization. The five
wavelengths omitted by that export had zero response in every channel.
[colorSpec scanner dataset](https://search.r-project.org/CRAN/refmans/colorSpec/html/scanner.html)

Filmviz integrates the calibrated scanner responses over the simulated negative
model's wavelength support and references the result to the modeled base
transmission. A stock's approximate dye and base spectra carry that
approximation into ADX. Characteristic-curve interpretation continues to use
the stock's measured density system. The ADX10 and ADX16 code packing uses
[SMPTE ST 2065-3](https://pub.smpte.org/pub/st2065-3/st2065-3-2020.pdf).
