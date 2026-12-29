#!/usr/bin/env python3
"""Deterministic format, precision, provenance and cross-language reader checks."""

import copy
import importlib.util
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("profile_import", ROOT / "tests/compact_profile_fixture.py")
imp = importlib.util.module_from_spec(spec)
spec.loader.exec_module(imp)
READER_TEST = None
INSPECTOR = None


def fixture():
    def series(name, record, samples, x_quantity="log10_relative_exposure", x_unit="log10(relative_exposure)"):
        return {"id": name, "record": record, "role": "characteristic", "origin": "digitized_trace",
                "source_refs": ["technical"], "x": {"quantity": x_quantity, "unit": x_unit,
                "coordinate_scale": "linear"}, "y": {"quantity": "density", "unit": "density",
                "coordinate_scale": "linear", "measurement_system": "ISO_Status_M", "reference": "gross"},
                "samples": samples, "sample_domain": [samples[0][0], samples[-1][0]],
                "domain_basis": "published_trace", "interpolation": "linear_in_stored_coordinates",
                "uncertainties": ["Source-visible negative trace overshoot is retained."]}
    characteristic = series("red", "R", [[-1.0, -0.001], [0.0, 0.2], [1.00000000001, 0.9]])
    spectral = series("blue", "B", [[400.0, 0.1], [550.0, 0.2], [700.0, 0.3]], "wavelength", "nm")
    spectral["role"] = "spectral_sensitivity"
    spectral["y"].update(quantity="log10_sensitivity", unit="relative_log10_sensitivity",
                         measurement_system="relative", reference="unspecified")
    def group(name, kind, curves, observations=None):
        return {"id": name, "kind": kind, "variant": "standard", "availability": "available",
                "conditions": {"process": "ECN-2"}, "series": curves,
                "observations": observations or [], "notes": [], "axis_evidence_ref": "reviews/ticks.json"}
    return {"id": "fixture-color", "schema_version": "3.1.0", "status": "draft",
            "stock": {"manufacturer": "Test", "name": "Fixture color negative", "codes": ["0000"],
                      "function": "negative", "image_type": "color", "process": "ECN-2", "metadata": {}},
            "sources": [{"id": "technical", "sha256": "a" * 64, "path": "source.pdf", "kind": "technical_pdf"}],
            "variants": [{"id": "standard", "process": "ECN-2", "process_type": "negative",
                          "image_polarity": "negative", "notes": []}],
            "renderer_policy": "external_to_measurements", "audit_ref": "reviews/audit.json",
            "measurement_groups": [group("characteristic", "characteristic", [characteristic]),
                                   group("spectral", "spectral_sensitivity", [spectral]),
                                   group("grain", "granularity", [], [{"quantity": "rms_granularity",
                                        "unit": "rms_granularity_number", "value": 14,
                                        "conditions": {"aperture_um": 48}}])]}


def provenance(profile):
    return {"source_revision": "0" * 40, "source_json_sha256": imp.digest(imp.canonical(profile)),
            "source_profile": "profiles/Fixture.json", "importer_sha256": "1" * 64,
            "validator_sha256": "2" * 64, "schema_sha256": "3" * 64}


class ImportTests(unittest.TestCase):
    def test_round_trip_metadata_and_precision(self):
        source = fixture()
        original = copy.deepcopy(source)
        payload, precision = imp.encode(source, provenance(source))
        self.assertEqual(source, original)
        self.assertLessEqual(imp.verify(payload, source), 2e-7)
        identity, curves, metadata = imp.decode(payload)
        self.assertEqual(identity[5], "draft")
        self.assertEqual(curves[0]["samples"][-1][0], 1.00000000001)
        self.assertLess(curves[0]["samples"][0][1], 0)
        self.assertEqual(metadata["measurement_groups"][2], source["measurement_groups"][2])
        self.assertEqual(metadata["variants"], source["variants"])
        self.assertTrue(all(p["maximum_scaled_error"] <= 1e-7 for p in precision))

    def test_determinism_and_changed_inputs(self):
        source = fixture()
        a, _ = imp.encode(source, provenance(source))
        b, _ = imp.encode(copy.deepcopy(source), provenance(source))
        self.assertEqual(a, b)
        source["measurement_groups"][0]["series"][0]["samples"][0][1] = -0.002
        c, _ = imp.encode(source, provenance(source))
        self.assertNotEqual(a, c)
        prov = provenance(source)
        prov["source_revision"] = "f" * 40
        self.assertNotEqual(c, imp.encode(source, prov)[0])

    def test_invalid_points_and_float_overflow(self):
        for value in (float("nan"), float("inf"), 1e100):
            source = fixture()
            source["measurement_groups"][0]["series"][0]["samples"][0][1] = value
            with self.assertRaises((ValueError, OverflowError)):
                imp.encode(source, provenance(fixture()))
        source = fixture()
        source["measurement_groups"][0]["series"][0]["samples"][1][0] = -1
        with self.assertRaises(ValueError):
            imp.encode(source, provenance(source))

    def test_malformed_binary(self):
        source = fixture()
        data, _ = imp.encode(source, provenance(source))
        mutations = [data[:-1], data + b"x", b"badmagic" + data[8:]]
        for offset, value in ((8, 999), (16, 0), (20, 0xffffffff), (48, 0xffffffff)):
            mutated = bytearray(data)
            struct.pack_into("<I", mutated, offset, value)
            mutations.append(mutated)
        for bad in mutations:
            with self.assertRaises(ValueError):
                imp.decode(bad)

    def test_cpp_reader_and_sampler(self):
        if READER_TEST is None:
            self.skipTest("C++ reader executable was not supplied")
        source = fixture()
        data, _ = imp.encode(source, provenance(source))
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "fixture.fvprofile"
            path.write_bytes(data)
            result = subprocess.run([READER_TEST, str(path)], text=True, capture_output=True)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            if INSPECTOR:
                result = subprocess.run([INSPECTOR, str(path), "--dump-curves"], text=True, capture_output=True)
                self.assertEqual(result.returncode, 0, result.stderr)
                decoded = json.loads(result.stdout)
                self.assertEqual(decoded["id"], source["id"])
                self.assertEqual(decoded["source_status"], "draft")
                expected = imp.decode(data)[1]
                for a, b in zip(decoded["curves"], expected):
                    self.assertEqual(a["id"], b["id"])
                    self.assertEqual(a["samples"], [list(p) for p in b["samples"]])


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("--reader-test")
    parser.add_argument("--inspector")
    args, rest = parser.parse_known_args()
    READER_TEST, INSPECTOR = args.reader_test, args.inspector
    unittest.main(argv=[sys.argv[0]] + rest)
