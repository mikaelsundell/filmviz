"""Synthetic FVPROF test-fixture codec; no source checkout, stock data or exporter CLI.

This supports deterministic malformed/round-trip fixtures for the public C++
consumer tests. Production package export is external to this consumer repository.
"""
import argparse
import copy
import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
VERSION = "1.0.0"
MAGIC = b"FVPROF\0\0"
HEADER = struct.Struct("<8s14I")
DIRECTORY = struct.Struct("<19I")
POINT = struct.Struct("<df")
MAX_BYTES = 64 * 1024 * 1024
POLICY = {
    "version": 1,
    "coordinates": "native_float64",
    "values": "float32",
    "resampling": "none_preserve_native_knots",
    "outside_domain": "unsupported_no_extrapolation",
    "maximum_scaled_value_error": 1e-7,
    "renderer_integration": "none",
}
FIELDS = ("group_id", "kind", "variant_id", "id", "record", "role", "origin",
          "x_quantity", "x_unit", "x_scale", "y_quantity", "y_unit", "y_scale",
          "measurement_system", "reference", "interpolation", "domain_basis")


def canonical(value):
    # Deterministic local serialization, not a claim of RFC 8785 canonicalization.
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False,
                      allow_nan=False).encode("utf-8")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def float32(value):
    result = struct.unpack("<f", struct.pack("<f", value))[0]
    if not math.isfinite(result):
        raise ValueError("sample cannot be represented as finite float32")
    return result


def flattened(profile):
    for group in profile["measurement_groups"]:
        for series in group["series"]:
            yield group, series


def descriptor(group, series):
    x, y = series["x"], series["y"]
    return (group["id"], group["kind"], group["variant"], series["id"], series["record"],
            series["role"], series["origin"], x["quantity"], x["unit"], x["coordinate_scale"],
            y["quantity"], y["unit"], y["coordinate_scale"], y["measurement_system"],
            y["reference"], series["interpolation"], series["domain_basis"])


def encode(profile, provenance):
    """Return reproducible bytes and per-series numeric-conversion evidence."""
    stock = profile["stock"]
    strings = [profile["id"], stock["name"], stock["manufacturer"], stock["function"],
               stock["image_type"], profile["status"], profile["schema_version"],
               provenance["source_revision"], provenance["source_json_sha256"],
               digest(canonical(POLICY)), VERSION]
    interned = {text: i for i, text in reversed(list(enumerate(strings)))}

    def intern(text):
        if not isinstance(text, str) or "\0" in text:
            raise ValueError("profile strings must be NUL-free UTF-8 strings")
        if text not in interned:
            interned[text] = len(strings)
            strings.append(text)
        return interned[text]

    metadata = copy.deepcopy(profile)
    metadata["filmviz_import"] = dict(provenance, importer_version=VERSION,
                                      policy=POLICY, policy_sha256=digest(canonical(POLICY)))
    directory, points, precision = bytearray(), bytearray(), []
    offset = 0
    decoded_string_bytes = 0
    identities = set()
    for index, ((group, series), (_, stripped)) in enumerate(zip(flattened(profile), flattened(metadata))):
        fields = descriptor(group, series)
        identity = (group["variant"], group["id"], series["id"])
        if identity in identities:
            raise ValueError("duplicate series identity: " + repr(identity))
        identities.add(identity)
        samples = series["samples"]
        if len(samples) < 2:
            raise ValueError("series must contain at least two native samples")
        indices = [intern(text) for text in fields]
        decoded_string_bytes += sum(len(text.encode("utf-8")) for text in fields)
        if decoded_string_bytes > MAX_BYTES:
            raise ValueError("decoded curve strings exceed runtime memory limit")
        directory.extend(DIRECTORY.pack(*indices, offset, len(samples)))
        maximum_error, maximum_scaled_error, previous = 0.0, 0.0, -math.inf
        for x, y in samples:
            if not math.isfinite(x) or not math.isfinite(y) or x <= previous:
                raise ValueError("non-finite sample or non-increasing native coordinates")
            previous = x
            value = float32(y)
            error = abs(value - y)
            maximum_error = max(maximum_error, error)
            maximum_scaled_error = max(maximum_scaled_error, error / max(1.0, abs(y)))
            points.extend(POINT.pack(x, value))
        if maximum_scaled_error > POLICY["maximum_scaled_value_error"]:
            raise ValueError("float32 conversion exceeds declared tolerance")
        stripped.pop("samples")
        stripped["packed_series_index"] = index
        precision.append({"group": group["id"], "variant": group["variant"], "series": series["id"],
                          "samples": len(samples), "quantity": series["y"]["quantity"],
                          "unit": series["y"]["unit"], "maximum_absolute_error": maximum_error,
                          "maximum_scaled_error": maximum_scaled_error})
        offset += len(samples)
    if any(not isinstance(text, str) or "\0" in text or not text for text in strings[:11]):
        raise ValueError("missing or invalid stock identity/provenance")
    string_data = b"".join(text.encode("utf-8") + b"\0" for text in strings)
    meta_data = canonical(metadata)
    directory_offset = HEADER.size + len(string_data)
    points_offset = directory_offset + len(directory)
    metadata_offset = points_offset + len(points)
    size = metadata_offset + len(meta_data)
    if size > MAX_BYTES or len(strings) > 1000000 or len(precision) > 100000:
        raise ValueError("compact profile exceeds format limits")
    header = HEADER.pack(MAGIC, 1, HEADER.size, size, len(strings), len(string_data),
                         len(precision), offset, len(meta_data), HEADER.size,
                         directory_offset, points_offset, metadata_offset, 0, 0)
    return header + string_data + directory + points + meta_data, precision


def decode(payload):
    """Strict verification decoder, separate from the C++ runtime reader."""
    if not HEADER.size <= len(payload) <= MAX_BYTES:
        raise ValueError("invalid package length")
    magic, *h = HEADER.unpack_from(payload)
    if magic != MAGIC or h[0:2] != [1, HEADER.size] or h[12:] != [0, 0] or h[2] != len(payload):
        raise ValueError("unsupported package header")
    _, _, _, string_count, string_bytes, series_count, point_count, metadata_bytes, so, do, po, mo, _, _ = h
    if (so != HEADER.size or do != so + string_bytes or po != do + series_count * DIRECTORY.size
            or mo != po + point_count * POINT.size or len(payload) != mo + metadata_bytes
            or string_count < 11 or string_count > min(string_bytes, 1000000) or series_count > 100000):
        raise ValueError("invalid sections or counts")
    blob = payload[so:do]
    if not blob.endswith(b"\0"):
        raise ValueError("unterminated string table")
    strings = blob[:-1].decode("utf-8").split("\0")
    if len(strings) != string_count or not all(strings[:11]):
        raise ValueError("invalid identity/string table")
    if strings[6] != "3.1.0" or not all(re.fullmatch(r"[0-9a-f]{64}", strings[i]) for i in (8, 9)):
        raise ValueError("invalid schema or digests")
    curves, next_point, identities = [], 0, set()
    for index in range(series_count):
        *refs, offset, count = DIRECTORY.unpack_from(payload, do + index * DIRECTORY.size)
        if max(refs) >= string_count or offset != next_point or count < 2 or offset + count > point_count:
            raise ValueError("invalid series descriptor")
        curve = dict(zip(FIELDS, (strings[i] for i in refs)))
        identity = curve["variant_id"], curve["group_id"], curve["id"]
        if identity in identities:
            raise ValueError("duplicate series")
        identities.add(identity)
        if curve["interpolation"] not in ("linear_in_stored_coordinates", "unspecified"):
            raise ValueError("unsupported interpolation")
        samples = [POINT.unpack_from(payload, po + (offset + i) * POINT.size) for i in range(count)]
        if any(not math.isfinite(x) or not math.isfinite(y) for x, y in samples):
            raise ValueError("non-finite sample")
        if any(a[0] >= b[0] for a, b in zip(samples, samples[1:])):
            raise ValueError("non-increasing coordinates")
        curve["samples"] = samples
        curves.append(curve)
        next_point += count
    if next_point != point_count:
        raise ValueError("unreferenced points")
    metadata = json.loads(payload[mo:].decode("utf-8"))
    if not isinstance(metadata, dict):
        raise ValueError("invalid metadata object")
    return strings[:11], curves, metadata


def verify(payload, source):
    identity, curves, metadata = decode(payload)
    if identity[0] != source["id"] or len(curves) != sum(1 for _ in flattened(source)):
        raise ValueError("profile identity or series count mismatch")
    restored = copy.deepcopy(metadata)
    restored.pop("filmviz_import")
    expected_identity = [source["id"], source["stock"]["name"], source["stock"]["manufacturer"],
                         source["stock"]["function"], source["stock"]["image_type"], source["status"],
                         source["schema_version"]]
    provenance = metadata["filmviz_import"]
    if identity[:7] != expected_identity or identity[7:] != [provenance["source_revision"],
            provenance["source_json_sha256"], digest(canonical(POLICY)), VERSION]:
        raise ValueError("identity/provenance directory differs from validated metadata")
    if provenance["policy"] != POLICY or provenance["policy_sha256"] != identity[9]:
        raise ValueError("preparation policy mismatch")
    maximum_interior_scaled_error = 0.0
    for index, ((group, series), (_, stripped), curve) in enumerate(zip(flattened(source), flattened(restored), curves)):
        if tuple(curve[key] for key in FIELDS) != descriptor(group, series):
            raise ValueError("descriptor round-trip mismatch")
        if stripped.pop("packed_series_index") != index:
            raise ValueError("metadata-to-directory association mismatch")
        stripped["samples"] = series["samples"]
        if len(series["samples"]) != len(curve["samples"]):
            raise ValueError("sample count round-trip mismatch")
        for (x, y), (px, py) in zip(series["samples"], curve["samples"]):
            if px != x or py != float32(y):
                raise ValueError("numeric round-trip mismatch")
        # Undefined interpolation is preserved, never given invented interior values.
        if series["interpolation"] != "linear_in_stored_coordinates":
            continue
        # Independent points between every pair of knots, not only saved knots.
        for (x0, y0), (x1, y1), (_, p0), (_, p1) in zip(
                series["samples"], series["samples"][1:], curve["samples"], curve["samples"][1:]):
            for t in (0.25, 0.5, 0.75):
                expected = (1 - t) * y0 + t * y1
                actual = float32((1 - t) * p0 + t * p1)
                scaled_error = abs(actual - expected) / max(1.0, abs(y0), abs(y1))
                maximum_interior_scaled_error = max(maximum_interior_scaled_error, scaled_error)
    if restored != source:
        raise ValueError("metadata round-trip mismatch")
    if maximum_interior_scaled_error > 2 * POLICY["maximum_scaled_value_error"]:
        raise ValueError("interior interpolation error exceeds tolerance")
    return maximum_interior_scaled_error

