#!/usr/bin/env python3
"""Check the offline probe against known products and independent integration."""
import json
import math
from pathlib import Path
import subprocess
import sys
import unittest

PROBE = Path(sys.argv.pop(1)).resolve()


class StatusMProbeTests(unittest.TestCase):
    def call(self, request):
        result = subprocess.run([str(PROBE)], input=json.dumps(request), text=True,
                                capture_output=True, check=True)
        return json.loads(result.stdout)

    def test_published_product_peaks_and_constant_density(self):
        result = self.call({'wavelengths': [450, 540, 640], 'spectra': [[0, 0, 0], [1, 1, 1]]})
        self.assertEqual(result['weights'][0][2], 1)
        self.assertEqual(result['weights'][1][1], 1)
        self.assertEqual(result['weights'][2][0], 1)
        for expected, measured in zip((0, 1), result['measurements']):
            for value in measured:
                self.assertAlmostEqual(value, expected, places=12)

    def test_independent_transmission_integration(self):
        grid = list(range(405, 701, 5))
        density = [0.2 + 0.6 * math.exp(-((nm - 500) / 70) ** 2) for nm in grid]
        result = self.call({'wavelengths': grid, 'spectra': [density]})
        for channel in range(3):
            denominator = sum(row[channel] for row in result['weights'])
            numerator = sum(10 ** -d * row[channel] for d, row in zip(density, result['weights']))
            self.assertAlmostEqual(result['measurements'][0][channel],
                                   -math.log10(numerator / denominator), places=7)

    def test_invalid_inputs_fail(self):
        for request in ({'wavelengths': [450]}, {'wavelengths': [540, 450]},
                        {'wavelengths': [450, 450]}, {'wavelengths': [5000, 5100]},
                        {'wavelengths': [450, 540], 'spectra': [[1]]},
                        {'wavelengths': [450, 540], 'spectra': [[1, float('nan')]]}):
            with self.subTest(request=request):
                result = subprocess.run([str(PROBE)], input=json.dumps(request), text=True,
                                        capture_output=True)
                self.assertNotEqual(result.returncode, 0)


if __name__ == '__main__':
    unittest.main()
