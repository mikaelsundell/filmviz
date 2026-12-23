#!/usr/bin/env python3
"""Check that shipped packages cover the pinned import inventory, without upstream access."""
import hashlib
import json
from pathlib import Path
import sys
root=Path(sys.argv[1])
assets=root/'profiles/native'
catalog=json.loads((assets/'catalog.json').read_text())
assert len(catalog['profiles'])>=44
variant_count=sum(len(p['variants']) for p in catalog['profiles'])
assert variant_count>=57
assert len({p['id'] for p in catalog['profiles']})==len(catalog['profiles'])
for profile in catalog['profiles']:
    asset=(assets/profile['asset']).resolve()
    assert asset.parent==assets.resolve()
    assert asset.suffix=='.fvprofile'
    assert hashlib.sha256(asset.read_bytes()).hexdigest()==profile['asset_sha256']
assert not list((root/'profiles').rglob('*.csv')), 'retired stock CSV resources remain'
print('Native inventory:',len(catalog['profiles']),'stocks,',variant_count,'variants; no stock CSVs')
