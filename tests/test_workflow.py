#!/usr/bin/env python3
"""Developer workflow safety and performance-baseline compatibility checks."""
import argparse
import copy
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
sys.dont_write_bytecode=True
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools/development'))
import workflow as w
import launch_app as app
import ast


class WorkflowTests(unittest.TestCase):
    def test_ofx_build_targets_bundle_without_installing(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary)
            args=argparse.Namespace(mode='ofx', generator=None, ofx_install_dir=None,
                cmake_arg=[], configure_only=False, jobs=2, dry_run=True)
            with patch.object(w, 'run_logged', return_value={}) as run:
                w.build(args, 'Release', root, root, 'cmake', root, 'filmviz_ofx_bundle')
            commands=[list(map(str, call.args[0])) for call in run.call_args_list]
            self.assertIn('-DFILMVIZ_BUILD_OFX=ON', commands[0])
            self.assertEqual(commands[1][-2:], ['--target', 'filmviz_ofx_bundle'])
            self.assertFalse(any('--install' in command for command in commands))

    def test_missing_openfx_initializes_before_configuration(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / '.git').write_text('gitdir: worktree')
            args = argparse.Namespace(mode='ofx', cmake_arg=[], generator=None,
                ofx_install_dir=None, configure_only=True, dry_run=False)
            commands = []
            def run(command, *unused):
                commands.append(list(map(str, command)))
                if command[0] == 'git':
                    header = root / 'external/openfx/include/ofxImageEffect.h'
                    header.parent.mkdir(parents=True)
                    header.touch()
                return {}
            with patch.object(w, 'ROOT', root), patch.object(w, 'run_logged', side_effect=run):
                w.build(args, 'Release', root / 'build', root, 'cmake', root / 'logs')
                self.assertEqual(commands[0], ['git', 'submodule', 'update', '--init', '--recursive'])
                self.assertEqual(commands[1][0], 'cmake')
                commands.clear()
                w.build(args, 'Release', root / 'build', root, 'cmake', root / 'logs')
                self.assertEqual(commands[0][0], 'cmake')

    def test_openfx_dry_run_does_not_initialize(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / '.git').mkdir()
            args = argparse.Namespace(mode='build', cmake_arg=[], dry_run=True)
            with patch.object(w, 'ROOT', root), patch.object(w.subprocess, 'Popen') as process:
                steps = w.ensure_openfx(args, root / 'build', root / 'logs', {})
            process.assert_not_called()
            self.assertTrue(steps[0]['dry_run'])
            self.assertFalse((root / 'logs').exists())

    def test_openfx_explicit_sdk_and_disabled_build_skip_git(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            overrides = [['-DFILMVIZ_BUILD_OFX:BOOL=OFF'],
                         ['-DFILMVIZ_OFX_INCLUDE_DIR=/custom/sdk'],
                         ['-DFILMVIZ_OFX_ROOT=/custom/openfx']]
            with patch.object(w, 'ROOT', root), patch.object(w, 'run_logged') as run:
                for arguments in overrides:
                    args = argparse.Namespace(mode='build', cmake_arg=arguments, dry_run=False)
                    self.assertEqual(w.ensure_openfx(args, root / 'build', root / 'logs', {}), [])
                header = root / 'sdk/ofxImageEffect.h'
                header.parent.mkdir(); header.touch()
                args.cmake_arg = []
                self.assertEqual(w.ensure_openfx(args, root / 'build', root / 'logs',
                                                {'OFX_HEADER_DIR': str(header.parent)}), [])
            run.assert_not_called()

    def test_openfx_missing_from_archive_reports_setup_options(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            args = argparse.Namespace(mode='build', cmake_arg=[], dry_run=False)
            with patch.object(w, 'ROOT', root), self.assertRaisesRegex(ValueError, 'Git checkout'):
                w.ensure_openfx(args, root / 'build', root / 'logs', {})

    def test_openfx_failure_stops_before_configure(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / '.git').mkdir()
            args = argparse.Namespace(mode='build', cmake_arg=[], generator=None,
                configure_only=True, dry_run=False)
            with patch.object(w, 'ROOT', root), patch.object(w, 'run_logged',
                    side_effect=RuntimeError('Git failed')) as run:
                with self.assertRaisesRegex(RuntimeError, 'Git failed'):
                    w.build(args, 'Release', root / 'build', root, 'cmake', root / 'logs')
            self.assertEqual(run.call_count, 1)

    def test_ofx_override_cannot_be_silently_ignored(self):
        with self.assertRaises(SystemExit) as failure:
            w.main(['ofx', 'release', '--no-build', '--ofx-install-dir', 'unused'])
        self.assertEqual(failure.exception.code, 2)

    def test_baseline_identity_is_hardware_workload_configuration_specific(self):
        profile={'hardware':{'cpu':'A'},'configuration':'Release','workload':{'grid':17},'native_catalog_sha256':'abc','runs':3}
        more=copy.deepcopy(profile);more['runs']=9
        self.assertEqual(w.baseline_key(profile),w.baseline_key(more))
        for field,value in [('hardware',{'cpu':'B'}),('configuration','Debug'),('workload',{'grid':33}),('native_catalog_sha256','def'),('renderer_policy_sha256','changed')]:
            changed=copy.deepcopy(profile);changed[field]=value
            self.assertNotEqual(w.baseline_key(profile),w.baseline_key(changed))

    def test_baseline_saves_are_explicit_and_reject_concurrent_changes(self):
        with tempfile.TemporaryDirectory() as directory:
            path=Path(directory)/'baseline.json'
            profile={'hardware':{'cpu':'A'},'runs':3}
            report={'profile':profile,'measurements':{'direct':{'median':1.0}}}
            self.assertEqual(w.load_baseline(path,profile),(None,None))
            self.assertFalse(path.exists())
            w.save_baseline(path,None,report)
            original,previous=w.load_baseline(path,profile)
            self.assertEqual(previous,report)
            with self.assertRaises(ValueError):
                w.load_baseline(path,{'hardware':{'cpu':'B'},'runs':3})
            changed=copy.deepcopy(report);changed['recorded_on']='concurrent run'
            w.write_json(path,changed)
            with self.assertRaises(ValueError):w.save_baseline(path,original,report)
            self.assertEqual(json.loads(path.read_text()),changed)
            self.assertFalse(path.with_suffix('.lock').exists())

    def test_shared_baseline_omits_local_paths_and_logs(self):
        report={key:{} for key in ('profile','source','measurements')}
        report.update(recorded_on='now',checksum=1,scope='CPU',environment={'build_dir':'private path'},comparison={'baseline':'private path'})
        record=w.baseline_record(report)
        self.assertNotIn('environment',record)
        self.assertNotIn('comparison',record)
        self.assertEqual(record['profile'],report['profile'])

    def test_prefix_reuses_cache_and_prevents_mixed_dependencies(self):
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,{},clear=True):
            root=Path(temporary).resolve();prefix=root/'vendor prefix';prefix.mkdir()
            (root/'CMakeCache.txt').write_text('CMAKE_PREFIX_PATH:PATH='+str(prefix)+'\n')
            args=argparse.Namespace(thirdparty_dir=None)
            self.assertEqual(w.prefix_for(args,root,'Release'),prefix.resolve())
            wrong=root/'other prefix';wrong.mkdir();args.thirdparty_dir=wrong
            with self.assertRaises(ValueError):w.prefix_for(args,root,'Release')

    def test_executable_discovery_supports_multi_config_and_spaces(self):
        with tempfile.TemporaryDirectory(prefix='filmviz build ') as temporary:
            root=Path(temporary).resolve();folder=root/'bin/Release';folder.mkdir(parents=True)
            binary=folder/('filmviz_benchmark.exe' if os.name=='nt' else 'filmviz_benchmark')
            binary.write_bytes(b'fixture')
            self.assertEqual(w.executable(root,'Release','filmviz_benchmark'),binary.resolve())
            with self.assertRaises(ValueError):w.executable(root,'Debug','filmviz_benchmark')

    def test_failed_child_propagates_and_keeps_diagnostic_log(self):
        with tempfile.TemporaryDirectory() as temporary:
            log=Path(temporary)/'child.log'
            with self.assertRaises(RuntimeError):
                w.run_logged([sys.executable,'-c','import sys; print("expected diagnostic"); sys.exit(3)'],log,os.environ.copy(),echo=False)
            self.assertIn('expected diagnostic',log.read_text())

    def test_dry_run_never_executes_or_creates_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            log=Path(temporary)/'not-created/child.log'
            result=w.run_logged(['missing-executable with spaces','argument'],log,os.environ.copy(),dry_run=True)
            self.assertTrue(result['dry_run']);self.assertFalse(log.exists())


class AppLauncherTests(unittest.TestCase):
    def cache(self, root, extra=''):
        (root/'CMakeCache.txt').write_text('_Python3_EXECUTABLE:INTERNAL='+sys.executable+'\n'
            +'CMAKE_HOME_DIRECTORY:INTERNAL='+str(root)+'\n'+extra)

    def module(self, folder):
        folder.mkdir(parents=True,exist_ok=True)
        (folder/'filmviz_app.py').write_text('')
        (folder/'filmviz_python.fixture.so').write_bytes(b'fixture')

    def test_exact_single_and_multi_configuration_selection(self):
        with tempfile.TemporaryDirectory(prefix='filmviz app ') as temporary:
            root=Path(temporary).resolve();self.cache(root,'CMAKE_BUILD_TYPE:STRING=Debug\n')
            self.module(root)
            self.assertEqual(app.launch_plan(root,'Debug')['runtime'],str(root))
            with self.assertRaises(ValueError):app.launch_plan(root,'Release')
            self.cache(root,'CMAKE_CONFIGURATION_TYPES:STRING=Debug;Release\n')
            self.module(root/'Debug')
            self.assertEqual(app.launch_plan(root,'Debug')['runtime'],str(root/'Debug'))
            # Never use the stale root module as a missing multi-config Release.
            with self.assertRaises(ValueError):app.launch_plan(root,'Release')

    def test_environment_uses_configured_prefix_and_python_version(self):
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,{},clear=True):
            root=Path(temporary).resolve();prefix=root/'vendor.debug';prefix.mkdir()
            (prefix/'lib/python3.9/site-packages').mkdir(parents=True)
            (prefix/'plugins/platforms').mkdir(parents=True)
            self.cache(root,'CMAKE_PREFIX_PATH:PATH='+str(prefix)+'\n')
            self.module(root)
            plan=app.launch_plan(root,'Debug')
            with patch.object(app.sys,'platform','darwin'):
                environment=app.application_environment(plan,'3.9')
            self.assertEqual(environment['PYTHONPATH'].split(os.pathsep)[0],str(root))
            self.assertIn(str(prefix/'lib/python3.9/site-packages'),environment['PYTHONPATH'])
            self.assertEqual(environment['DYLD_IMAGE_SUFFIX'],'_debug')
            self.assertEqual(environment['QT_PLUGIN_PATH'],str(prefix/'plugins'))

    def test_direct_gui_cache_discovery_from_build_root(self):
        # Execute only path discovery: importing the GUI would open the real app.
        source=w.ROOT/'python/filmviz_app.py'
        tree=ast.parse(source.read_text())
        function=next(node for node in tree.body if isinstance(node,ast.FunctionDef) and node.name=='_add_local_paths')
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,{},clear=True),patch.object(sys,'path',list(sys.path)):
            root=Path(temporary).resolve();(root/'AGENTS.md').touch();(root/'python').mkdir()
            build=root/'build.debug';self.module(build)
            prefix=root/'vendor.debug';prefix.mkdir()
            self.cache(build,'CMAKE_PREFIX_PATH:PATH='+str(prefix)+'\n')
            namespace={'Path':Path,'os':os,'sys':sys,'__file__':str(build/'filmviz_app.py')}
            exec(compile(ast.Module(body=[function],type_ignores=[]),str(source),'exec'),namespace)
            project,prefixes,interpreter=namespace['_add_local_paths']()
            self.assertEqual(project,root)
            self.assertEqual(prefixes,[prefix])
            self.assertEqual(interpreter,Path(sys.executable))
            self.assertEqual(sys.path[0],str(build))

    def test_generator_change_rejects_existing_build(self):
        with tempfile.TemporaryDirectory() as temporary:
            root=Path(temporary).resolve()
            self.cache(root,'CMAKE_GENERATOR:INTERNAL=Unix Makefiles\n')
            args=argparse.Namespace(generator='Xcode',mode='build')
            with self.assertRaisesRegex(ValueError,'new --build-dir'):
                w.build(args,'Debug',root,root,'/cmake',root)

    def test_generator_environment_and_explicit_override(self):
        with tempfile.TemporaryDirectory() as temporary,patch.dict(os.environ,{'FILMVIZ_CMAKE_GENERATOR':'Xcode'},clear=True):
            root=Path(temporary).resolve();prefix=root/'vendor';prefix.mkdir()
            arguments=['build','debug','--thirdparty-dir',str(prefix),'--build-dir',str(root/'build'), '--dry-run']
            with patch.object(w,'cmake_tool',return_value='/cmake'),patch.object(w,'run_logged',return_value={}) as run:
                self.assertEqual(w.main(arguments),0)
                configure=run.call_args_list[0].args[0]
                self.assertEqual(configure[configure.index('-G')+1],'Xcode')
                run.reset_mock()
                self.assertEqual(w.main(arguments+['--generator','Ninja']),0)
                configure=run.call_args_list[0].args[0]
                self.assertEqual(configure[configure.index('-G')+1],'Ninja')



if __name__=='__main__':unittest.main()
