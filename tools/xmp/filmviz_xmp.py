#!/usr/bin/env python3
"""Adobe RGBTable v1 creative-profile codec, using Python's standard libraries.

Interoperability contract: pinned Adobe DNG SDK dng_big_table.cpp, revision
52ff589c0c55941630811c5f1af165ed7c6a63e5. No SDK or third-party decoder code is
included. MD5 is the format-mandated content ID, not a security primitive.
The film/color model and direct lattice sampling remain in Filmviz C++.
Default limits preserve the pinned SDK's 32-cubed compatibility contract.
Explicit allow_extended mode permits 63-cubed experiments verified in Camera Raw
28.0.1; it does not assert compatibility with older readers or import tools.
"""
from dataclasses import dataclass
import hashlib
import itertools
import math
import os
from pathlib import Path
import re
import struct
import tempfile
import uuid
import xml.etree.ElementTree as ET
import zlib

ALPHABET = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.-:+=^!/*?`'|()[]{}@%$#"
DIGITS = {character: index for index, character in enumerate(ALPHABET)}
CRS = 'http://ns.adobe.com/camera-raw-settings/1.0/'
RDF = 'http://www.w3.org/1999/02/22-rdf-syntax-ns#'
XMP = 'adobe:ns:meta/'
MAX_RAW = 48 + 6 * 32 ** 3
MAX_RAW_EXTENDED = 48 + 6 * 63 ** 3
MAX_XML = 2 * 1024 * 1024
for prefix, namespace in [('x', XMP), ('rdf', RDF), ('crs', CRS)]:
    ET.register_namespace(prefix, namespace)


def tag(namespace, name):
    return '{' + namespace + '}' + name


def fingerprint(raw):
    return hashlib.md5(raw, usedforsecurity=False).hexdigest().upper()


def encode85(data):
    pieces = []
    for position in range(0, len(data), 4):
        block = data[position:position + 4]
        number = int.from_bytes(block, 'little')
        for _ in range(len(block) + 1):
            number, digit = divmod(number, 85)
            pieces.append(ALPHABET[digit])
    return ''.join(pieces)


def decode85(text):
    if len(text) > MAX_XML:
        raise ValueError('Encoded table exceeds the supported size limit')
    text = ''.join(c for c in text if c not in ' \t\r\n')
    if not text or len(text) % 5 == 1:
        raise ValueError('Invalid Adobe base85 length')
    result = bytearray()
    for position in range(0, len(text), 5):
        block = text[position:position + 5]
        if any(c not in DIGITS for c in block):
            raise ValueError('Invalid Adobe base85 character')
        number = sum(DIGITS[c] * 85 ** n for n, c in enumerate(block))
        size = len(block) - 1
        if number >= 1 << (size * 8):
            raise ValueError('Overflow or noncanonical Adobe base85 block')
        result.extend(number.to_bytes(size, 'little'))
    return bytes(result)


def wrap(raw, *, allow_extended=False):
    parse_raw(raw, allow_extended=allow_extended)
    return encode85(struct.pack('<I', len(raw)) + zlib.compress(raw))


def unwrap(text, *, allow_extended=False):
    data = decode85(text)
    if len(data) < 6:
        raise ValueError('Truncated compressed table')
    expected, = struct.unpack_from('<I', data)
    if not 44 <= expected <= (MAX_RAW_EXTENDED if allow_extended else MAX_RAW):
        raise ValueError('Unsupported RGBTable decompression size')
    decoder = zlib.decompressobj()
    try:
        raw = decoder.decompress(data[4:], expected + 1)
    except zlib.error as error:
        raise ValueError('Invalid RGBTable zlib stream') from error
    if len(raw) != expected or not decoder.eof or decoder.unused_data or decoder.unconsumed_tail:
        raise ValueError('RGBTable size mismatch, trailing data or incomplete stream')
    parse_raw(raw, allow_extended=allow_extended)
    return raw


def ramp(index, size):
    return ((65535 * index + size // 2) // (size - 1)) & 65535


def quantize(value):
    if not math.isfinite(value):
        raise ValueError('Non-finite RGB sample')
    return int(math.floor(min(1.0, max(0.0, value)) * 65535 + 0.5))


@dataclass(frozen=True)
class Cube:
    size: int
    values: tuple  # Standard .cube traversal: red fastest, RGB tuples.

    def __post_init__(self):
        if not 2 <= self.size <= 65 or len(self.values) != self.size ** 3:
            raise ValueError('Invalid 3D cube size or sample count (supported: 2..65)')
        if any(len(rgb) != 3 or not all(math.isfinite(v) for v in rgb) for rgb in self.values):
            raise ValueError('Invalid or non-finite RGB cube samples')

    def at(self, red, green, blue):
        return self.values[(blue * self.size + green) * self.size + red]

    def sample(self, rgb):
        if len(rgb) != 3 or any(not math.isfinite(v) or not 0 <= v <= 1 for v in rgb):
            raise ValueError('Cube sampling requires finite unit-domain RGB')
        base = [min(self.size - 2, int(v * (self.size - 1))) for v in rgb]
        fraction = [v * (self.size - 1) - index for v, index in zip(rgb, base)]
        axes = sorted(range(3), key=lambda index: fraction[index], reverse=True)
        position = base[:]
        previous = self.at(*position)
        result = list(previous)
        for axis in axes:
            position[axis] += 1
            current = self.at(*position)
            for channel in range(3):
                result[channel] += fraction[axis] * (current[channel] - previous[channel])
            previous = current
        return tuple(result)


def read_cube(path):
    path = Path(path)
    if path.stat().st_size > 32 * 1024 * 1024:
        raise ValueError('Cube file is too large')
    size = None
    values = []
    for number, line in enumerate(path.read_text(encoding='utf-8-sig').splitlines(), 1):
        words = line.split('#', 1)[0].split()
        if not words:
            continue
        key = words[0].upper()
        if key == 'TITLE':
            continue
        if key == 'LUT_3D_SIZE' and len(words) == 2 and size is None:
            size = int(words[1])
            if not 2 <= size <= 65:
                raise ValueError('Source cube size must be 2..65')
        elif key in ('DOMAIN_MIN', 'DOMAIN_MAX', 'LUT_3D_INPUT_RANGE'):
            expected = {'DOMAIN_MIN': [0.0] * 3, 'DOMAIN_MAX': [1.0] * 3, 'LUT_3D_INPUT_RANGE': [0.0, 1.0]}[key]
            if list(map(float, words[1:])) != expected:
                raise ValueError('Only unit-domain cubes are supported')
        else:
            if size is None or len(words) != 3:
                raise ValueError('Unsupported cube syntax at line ' + str(number))
            values.append(tuple(map(float, words)))
            if len(values) > size ** 3:
                raise ValueError('Too many cube samples')
    if size is None:
        raise ValueError('Missing LUT_3D_SIZE')
    return Cube(size, tuple(values))


def atomic_write(path, data, overwrite=False):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(data)
        if overwrite:
            os.replace(temporary, path)
        else:
            # Same-directory hard link gives an atomic no-clobber publication.
            # Refuse unsupported filesystems rather than overwrite a raced file.
            os.link(temporary, path)
    finally:
        if temporary and temporary.exists():
            temporary.unlink()


def cube_bytes(cube, title, comments=()):
    title = title.replace('"', "'").replace('\n', ' ').replace('\r', ' ')
    lines = ['# ' + str(c).replace('\n', ' ').replace('\r', ' ') for c in comments]
    lines += ['TITLE "' + title + '"', 'LUT_3D_SIZE ' + str(cube.size), 'DOMAIN_MIN 0 0 0', 'DOMAIN_MAX 1 1 1']
    lines += [' '.join(format(v, '.9g') for v in rgb) for rgb in cube.values]
    return ('\n'.join(lines) + '\n').encode('utf-8')


def make_raw(size, evaluate, primaries=0, gamma=1, gamut=0, minimum=0.0, maximum=2.0, *, allow_extended=False):
    if not 2 <= size <= (63 if allow_extended else 32):
        raise ValueError('Adobe export divisions must be 2..32; default is 32')
    if primaries not in range(5) or gamma not in range(5) or gamut not in range(2):
        raise ValueError('Unsupported RGBTable enum')
    if not (math.isfinite(minimum) and math.isfinite(maximum) and 0 <= minimum <= 1 <= maximum <= 2):
        raise ValueError('Invalid profile amount limits')
    raw = bytearray(struct.pack('<4I', 1, 1, 3, size))
    clipped_samples = 0
    clipped_channels = 0
    low = [math.inf] * 3
    high = [-math.inf] * 3
    error = 0.0
    for indices in itertools.product(range(size), repeat=3):  # Blue fastest.
        values = tuple(evaluate(tuple(i / (size - 1) for i in indices)))
        if len(values) != 3 or not all(math.isfinite(v) for v in values):
            raise ValueError('RGB table evaluator returned invalid values')
        clipped_samples += int(any(v < 0 or v > 1 for v in values))
        encoded = []
        for channel, (index, value) in enumerate(zip(indices, values)):
            low[channel] = min(low[channel], value)
            high[channel] = max(high[channel], value)
            clipped_channels += int(value < 0 or value > 1)
            q = quantize(value)
            error = max(error, abs(q / 65535 - min(1.0, max(0.0, value))))
            encoded.append((q - ramp(index, size)) & 65535)
        raw.extend(struct.pack('<3H', *encoded))
    raw.extend(struct.pack('<3Idd', primaries, gamma, gamut, minimum, maximum))
    return bytes(raw), {'clipped_samples': clipped_samples, 'clipped_channels': clipped_channels,
                        'unclipped_minimum': low, 'unclipped_maximum': high, 'maximum_quantization_error': error}


def raw_from_cube(cube, size=32, primaries=0, gamma=1, *, allow_extended=False):
    if size == cube.size:
        # Avoid interpolation, including its rounding, when directly sampled at
        # the Adobe grid. Float coordinates select the exact original indices.
        return make_raw(size, lambda rgb: cube.at(*(int(round(v * (size - 1))) for v in rgb)), primaries, gamma, allow_extended=allow_extended)
    return make_raw(size, cube.sample, primaries, gamma, allow_extended=allow_extended)


def parse_raw(raw, *, allow_extended=False):
    if len(raw) < 44 or len(raw) > (MAX_RAW_EXTENDED if allow_extended else MAX_RAW):
        raise ValueError('Unsupported RGBTable raw length')
    kind, version, dimensions, size = struct.unpack_from('<4I', raw)
    if (kind, version, dimensions) != (1, 1, 3) or not 2 <= size <= (63 if allow_extended else 32):
        raise ValueError('Unsupported RGBTable type/version/dimensions/divisions')
    end = 16 + 6 * size ** 3
    if len(raw) not in (end + 28, end + 32):
        raise ValueError('RGBTable sample count/length mismatch')
    primaries, gamma, gamut, minimum, maximum = struct.unpack_from('<3Idd', raw, end)
    flags = struct.unpack_from('<I', raw, end + 28)[0] if len(raw) == end + 32 else 0
    if primaries not in range(5) or gamma not in range(5) or gamut not in range(2) or flags != 0:
        raise ValueError('Unsupported RGBTable metadata or flags')
    if not (math.isfinite(minimum) and math.isfinite(maximum) and 0 <= minimum <= 1 <= maximum <= 2):
        raise ValueError('Invalid RGBTable amount limits')
    samples = []
    for offset, indices in enumerate(itertools.product(range(size), repeat=3)):
        values = struct.unpack_from('<3H', raw, 16 + offset * 6)
        samples.append(tuple((v + ramp(i, size)) & 65535 for v, i in zip(values, indices)))
    return {'size': size, 'primaries': primaries, 'gamma': gamma, 'gamut': gamut,
            'minimum': minimum, 'maximum': maximum, 'flags': flags}, tuple(samples)


def validate_text(text, limit):
    if not isinstance(text, str) or len(text) > limit or any(ord(c) < 32 and c not in '\t\n\r' for c in text):
        raise ValueError('Invalid or oversized XMP metadata text')
    text.encode('utf-8')
    return text


def xmp_bytes(raw, name, group='Filmviz', description='', profile_uuid=None, *,
              copyright_notice='', contact_info='', allow_extended=False):
    parse_raw(raw, allow_extended=allow_extended)
    validate_text(name, 1024)
    validate_text(group, 1024)
    validate_text(description, 16384)
    validate_text(copyright_notice, 2048)
    validate_text(contact_info, 2048)
    identifier = (profile_uuid or uuid.uuid4().hex).upper()
    if not re.fullmatch('[0-9A-F]{32}', identifier):
        raise ValueError('Profile UUID must contain exactly 32 hexadecimal characters')
    digest = fingerprint(raw)
    root = ET.Element(tag(XMP, 'xmpmeta'))
    rdf = ET.SubElement(root, tag(RDF, 'RDF'))
    node = ET.SubElement(rdf, tag(RDF, 'Description'), {tag(RDF, 'about'): ''})
    attributes = {'PresetType': 'Look', 'Cluster': '', 'UUID': identifier, 'SupportsAmount': 'True',
        'SupportsColor': 'True', 'SupportsMonochrome': 'True', 'SupportsHighDynamicRange': 'False',
        'SupportsNormalDynamicRange': 'True', 'SupportsSceneReferred': 'True', 'SupportsOutputReferred': 'True',
        'RequiresRGBTables': 'False', 'ShowInPresets': 'True', 'ShowInQuickActions': 'False',
        'CameraModelRestriction': '', 'Copyright': copyright_notice, 'ContactInfo': contact_info, 'Version': '18.7',
        'ProcessVersion': '15.4', 'ConvertToGrayscale': 'False', 'RGBTable': digest,
        'Table_' + digest: wrap(raw, allow_extended=allow_extended), 'HasSettings': 'True'}
    for key, value in attributes.items():
        node.set(tag(CRS, key), value)
    for key, value in [('Name', name), ('ShortName', ''), ('SortName', ''), ('Group', group), ('Description', description)]:
        field = ET.SubElement(node, tag(CRS, key))
        alternate = ET.SubElement(field, tag(RDF, 'Alt'))
        ET.SubElement(alternate, tag(RDF, 'li'), {'{http://www.w3.org/XML/1998/namespace}lang': 'x-default'}).text = value
    data = ET.tostring(root, encoding='utf-8')
    inspected = inspect_bytes(data, allow_extended=allow_extended)
    if inspected['raw'] != raw:
        raise ValueError('XMP self-read did not reproduce the RGB table')
    return data


def inspect_bytes(data, *, allow_extended=False):
    if not data or len(data) > MAX_XML:
        raise ValueError('XMP file exceeds supported size limits')
    try:
        xml = data.decode('utf-8-sig')
    except UnicodeDecodeError as error:
        raise ValueError('XMP must use UTF-8 encoding') from error
    if '<!DOCTYPE' in xml.upper() or '<!ENTITY' in xml.upper():
        raise ValueError('DTD and entity declarations are not supported')
    try:
        root = ET.fromstring(xml)
    except ET.ParseError as error:
        raise ValueError('Invalid XMP XML') from error
    nodes = [node for node in root.iter() if tag(CRS, 'RGBTable') in node.attrib]
    if len(nodes) != 1:
        raise ValueError('Expected exactly one RGBTable reference')
    node = nodes[0]
    digest = node.get(tag(CRS, 'RGBTable'))
    if not re.fullmatch('[0-9A-Fa-f]{32}', digest or ''):
        raise ValueError('Invalid RGBTable fingerprint')
    payloads = [(candidate, key) for candidate in root.iter() for key in candidate.attrib
                if key.startswith(tag(CRS, 'Table_'))]
    expected = tag(CRS, 'Table_' + digest)
    if payloads != [(node, expected)]:
        raise ValueError('Missing, extra or contradictory embedded RGB table')
    raw = unwrap(node.attrib[expected], allow_extended=allow_extended)
    if fingerprint(raw) != digest.upper():
        raise ValueError('RGBTable fingerprint mismatch')
    metadata, samples = parse_raw(raw, allow_extended=allow_extended)
    return {'raw': raw, 'fingerprint': digest.upper(), 'metadata': metadata, 'samples': samples,
            'uuid': node.get(tag(CRS, 'UUID')),
            'copyright': node.get(tag(CRS, 'Copyright'), ''), 'contact': node.get(tag(CRS, 'ContactInfo'), ''),
            'convert_to_grayscale': node.get(tag(CRS, 'ConvertToGrayscale')) == 'True',
            'group': node.findtext('./' + tag(CRS, 'Group') + '/' + tag(RDF, 'Alt') + '/' + tag(RDF, 'li')),
            'description': node.findtext('./' + tag(CRS, 'Description') + '/' + tag(RDF, 'Alt') + '/' + tag(RDF, 'li')),
            'name': node.findtext('./' + tag(CRS, 'Name') + '/' + tag(RDF, 'Alt') + '/' + tag(RDF, 'li'))}


def inspect_file(path, *, allow_extended=False):
    path = Path(path)
    if path.stat().st_size > MAX_XML:
        raise ValueError('XMP file exceeds supported size limits')
    return inspect_bytes(path.read_bytes(), allow_extended=allow_extended)
