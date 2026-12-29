#!/usr/bin/env python3
"""Consumer bundle acceptance rejects inconsistent inputs before replacement."""
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('profile_install', ROOT/'tools/profile_import/install_profiles.py')
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)


class ProfileInstall(unittest.TestCase):
    def test_rejects_bad_hash_without_touching_destination(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp);source = root/'source';source.mkdir();output=root/'installed';output.mkdir();(output/'keep').write_text('unchanged')
            (source/'stock.fvprofile').write_bytes(b'bad')
            (source/'catalog.json').write_text(json.dumps({'format_version':1,'profiles':[{'id':'stock','asset':'stock.fvprofile','asset_sha256':'0'*64}]}))
            with self.assertRaises(ValueError):module.install(source,output,root/'inspector')
            self.assertEqual((output/'keep').read_text(),'unchanged')

    def test_accepts_runtime_only_bundle_and_excludes_reports(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);source=root/'source';source.mkdir();output=root/'installed';data=b'fixture'
            (source/'stock.fvprofile').write_bytes(data);(source/'private-report.json').write_text('not a runtime asset')
            (source/'catalog.json').write_text(json.dumps({'format_version':1,'profiles':[{'id':'stock','asset':'stock.fvprofile','asset_sha256':hashlib.sha256(data).hexdigest()}]}))
            with patch.object(module.subprocess,'run',return_value=subprocess.CompletedProcess([],0,'{"id":"stock"}','')):
                self.assertEqual(module.install(source,output,root/'inspector'),1)
            self.assertEqual({p.name for p in output.iterdir()},{'catalog.json','stock.fvprofile'})

    def test_installs_the_producer_skill(self):
        with tempfile.TemporaryDirectory() as temp:
            root=Path(temp);source=root/'source';source.mkdir();output=root/'installed';data=b'fixture'
            (source/'stock.fvprofile').write_bytes(data);(source/'SKILL.md').write_text('# Read film profiles\n')
            (source/'catalog.json').write_text(json.dumps({'format_version':1,'profiles':[{'id':'stock','asset':'stock.fvprofile','asset_sha256':hashlib.sha256(data).hexdigest()}]}))
            with patch.object(module.subprocess,'run',return_value=subprocess.CompletedProcess([],0,'{"id":"stock"}','')):
                module.install(source,output,root/'inspector')
            self.assertEqual((output/'SKILL.md').read_text(),'# Read film profiles\n')


if __name__ == '__main__':unittest.main()
