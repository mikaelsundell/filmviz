#!/usr/bin/env python3
"""Validate and install a prebuilt FVPROF bundle (catalogue, packages and the producer's SKILL.md); no source measurements needed."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def inspect_bundle(source, inspector):
    catalog = json.loads((source/'catalog.json').read_text())
    if catalog.get('format_version') != 1 or not catalog.get('profiles'):
        raise ValueError('Unsupported or empty profile catalogue')
    seen = set()
    for row in catalog['profiles']:
        name = row['asset']
        if Path(name).name != name or not name.endswith('.fvprofile') or name in seen:
            raise ValueError('Invalid or duplicate profile asset')
        seen.add(name)
        asset = source/name
        if hashlib.sha256(asset.read_bytes()).hexdigest() != row['asset_sha256']:
            raise ValueError('Profile checksum mismatch: '+name)
        result = subprocess.run([str(inspector), str(asset), '--iterations', '1'], check=True, text=True, capture_output=True)
        if json.loads(result.stdout)['id'] != row['id']:
            raise ValueError('Profile identity mismatch: '+name)
    return catalog, seen


def install(source, output, inspector):
    source, output, inspector = source.resolve(), output.resolve(), inspector.resolve()
    if source == output:
        raise ValueError('Source and destination must differ')
    catalog, names = inspect_bundle(source, inspector)
    output.parent.mkdir(parents=True, exist_ok=True)
    stage = Path(tempfile.mkdtemp(prefix='.profiles-incoming-', dir=output.parent))
    backup = None
    try:
        shutil.copy2(source/'catalog.json', stage/'catalog.json')
        if (source/'SKILL.md').is_file():
            # The producer's guide to reading the data travels with the packages.
            shutil.copy2(source/'SKILL.md', stage/'SKILL.md')
        for name in sorted(names):
            shutil.copy2(source/name, stage/name)
        inspect_bundle(stage, inspector)
        if output.exists():
            backup = Path(tempfile.mkdtemp(prefix='.profiles-previous-', dir=output.parent))
            backup.rmdir()
            output.replace(backup)
        try:
            stage.replace(output)
        except BaseException:
            if backup is not None:
                backup.replace(output)
                backup = None
            raise
        if backup is not None:
            shutil.rmtree(backup)
        return len(catalog['profiles'])
    finally:
        if stage.exists():
            shutil.rmtree(stage)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True, help='Prebuilt bundle containing catalog.json and .fvprofile files')
    parser.add_argument('--output', type=Path, default=Path('resources/profiles/native'))
    parser.add_argument('--inspector', type=Path, required=True, help='Built filmviz_profile_inspect executable')
    args = parser.parse_args()
    try:
        count = install(args.source, args.output, args.inspector)
    except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
        parser.exit(1, 'profile installation failed: '+str(error)+'\n')
    print(f'Installed {count} validated runtime profiles')


if __name__ == '__main__':
    main()
