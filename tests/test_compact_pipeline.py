#!/usr/bin/env python3
"""Synthetic semantic checks for the profile adapter, not physical validation."""
import argparse
import copy
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools/profile_import'))
import compact_profile_fixture as imp


def synthetic():
    spec = importlib.util.spec_from_file_location('fixture_helpers', ROOT / 'tests/test_profile_import.py')
    helpers = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helpers)
    profile = helpers.fixture()
    char, spectral = profile['measurement_groups'][:2]
    template = copy.deepcopy(char['series'][0])
    char['series'] = []
    for record in ['R', 'G', 'B']:
        item = copy.deepcopy(template)
        item.update(id='characteristic-' + record, record=record, samples=[[-2., .1], [0., 1.], [2., 2.]],
                    sample_domain=[-2., 2.])
        # Published with middle grey at x = 0, as the producer places it.
        item['x'].update(origin='middle_grey', published_origin='normal_exposure', published_offset=0.0,
                         alignment={'rule': 'midscale_neutral_status_m', 'reference_density': 1.0})
        char['series'].append(item)
    template = copy.deepcopy(spectral['series'][0])
    template['role'] = 'spectral_sensitivity'
    template['y'].update(unit='relative_log10_sensitivity', measurement_system='ISO_Status_M')
    spectral['series'] = []
    for record in ['R', 'G', 'B']:
        item = copy.deepcopy(template)
        item.update(id='sensitivity-' + record, record=record)
        spectral['series'].append(item)
    density = copy.deepcopy(char)
    density.update(id='density', kind='spectral_density', series=[])
    for role, reference, values in [('minimum_density', 'd_min', [.05, .06, .07]),
                                    ('neutral', 'midscale_neutral', [1., 1.1, 1.2])]:
        item = copy.deepcopy(template)
        item.update(id=role, record='none', role=role, samples=list(map(list, zip([400., 550., 700.], values))), sample_domain=[400.,700.])
        item['y'].update(quantity='spectral_density', unit='density', reference=reference)
        density['series'].append(item)
    profile['measurement_groups'].append(density)
    return profile


def semantic_fixtures(directory):
    good = synthetic()
    profiles = {'good': good}
    for name in ['wrong-system', 'normalized-density', 'absolute-sensitivity', 'lux-axis', 'reversal', 'ambiguous',
                 'inconsistent-spectra', 'unaligned', 'criteria']:
        profiles[name] = copy.deepcopy(good)
    for s in profiles['wrong-system']['measurement_groups'][0]['series']:
        s['y']['measurement_system'] = 'ISO_Status_A'
    profiles['normalized-density']['measurement_groups'][-1]['series'][0]['y'].update(quantity='normalized_dye_density',unit='dimensionless')
    for s in profiles['absolute-sensitivity']['measurement_groups'][1]['series']:
        s['y']['unit'] = 'log10((erg/cm^2)^-1)'
    for s in profiles['lux-axis']['measurement_groups'][0]['series']:
        s['x'].update(quantity='log10_exposure', unit='log10(lux*s)')
    # Two curves for one record at different density criteria: the lowest is used.
    criteria = profiles['criteria']['measurement_groups'][1]['series']
    for s in criteria:
        s['y']['criterion'] = 'density_1.0_above_d_min'
    for s in list(criteria):
        toe = copy.deepcopy(s)
        toe.update(id=s['id'] + '-toe', samples=[[x, y - 1] for x, y in s['samples']])
        toe['y']['criterion'] = 'density_0.3_above_d_min'
        criteria.append(toe)
    profiles['inconsistent-spectra']['measurement_groups'][-1]['series'][0]['samples'] = [[400.,2.],[550.,2.],[700.,2.]]
    for curve in profiles['unaligned']['measurement_groups'][0]['series']:
        curve['x'] = {k: v for k, v in curve['x'].items() if k not in ('published_origin', 'published_offset', 'alignment')}
        curve['x']['origin'] = 'normal_exposure'
    profiles['reversal']['variants'][0].update(process_type='reversal',image_polarity='positive')
    duplicate = copy.deepcopy(profiles['ambiguous']['measurement_groups'][1]['series'][0])
    duplicate.update(id='alternate',role='alternate')
    profiles['ambiguous']['measurement_groups'][1]['series'].append(duplicate)
    # Published net dye shapes can be deliberately tested in the total-density
    # approximation without turning their separate gross references into zero.
    profiles['own-net-dyes'] = copy.deepcopy(good)
    for role in ('cyan', 'magenta', 'yellow'):
        shape = copy.deepcopy(good['measurement_groups'][-1]['series'][0])
        shape.update(id=role, role=role, samples=[[400., .1], [550., .5], [700., .1]])
        shape['y'].update(quantity='normalized_dye_density', unit='dimensionless', measurement_system='diffuse_spectral',
                          reference='peak_normalized')
        profiles['own-net-dyes']['measurement_groups'][-1]['series'].append(shape)
    profiles['own-gross-dyes'] = copy.deepcopy(profiles['own-net-dyes'])
    profiles['own-gross-dyes']['measurement_groups'][-1]['series'][-1]['y']['reference'] = 'gross'
    profiles['own-net-only'] = copy.deepcopy(profiles['own-net-dyes'])
    profiles['own-net-only']['measurement_groups'][-1]['series'] = [
        s for s in profiles['own-net-only']['measurement_groups'][-1]['series']
        if s['role'] in ('cyan', 'magenta', 'yellow')]
    for name, profile in profiles.items():
        payload, _ = imp.encode(profile, {'source_revision':'0'*40,'source_json_sha256':imp.digest(imp.canonical(profile))})
        (directory/(name+'.fvprofile')).write_bytes(payload)
    payload=(directory/'good.fvprofile').read_bytes()
    metadata=imp.decode(payload)[2]
    metadata['measurement_groups'][0]['series'][0]['record']='B'
    metadata_offset=imp.HEADER.unpack_from(payload)[12]
    changed=payload[:metadata_offset]+imp.canonical(metadata)
    assert len(changed)==len(payload)
    (directory/'metadata-mismatch.fvprofile').write_bytes(changed)


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--adapter-test',type=Path,required=True)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory() as temporary:
        directory=Path(temporary)
        semantic_fixtures(directory)
        subprocess.run([str(args.adapter_test),str(directory)],check=True)
    return 0

if __name__=='__main__':raise SystemExit(main())
