"""Verify the array specialization using a local function and a private arena.

No game launches, game resources, timing measurements, or modifications to generated files.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from unittest.mock import patch as replace_method

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(REPO / 'tools'))
import m1_lua_array as patch


def check_sources(gen):
    virtual = {}
    for unit in patch.SITES:
        key = f'fable_2_recomp.{unit}.cpp'
        text = (gen / key).read_text(encoding='utf-8')
        pristine = patch.transform(text, unit, False)
        modified = patch.transform(pristine, unit)
        assert patch.transform(modified, unit) == modified
        assert patch.transform(modified, unit, False) == pristine
        assert patch.transform(pristine, unit, False) == pristine
        virtual[key] = pristine.replace('\n', '\r\n').encode()
        anchor = patch.SITES[unit][0]
        if unit == 233:
            reference = patch.body(pristine, unit)
            begin = modified.index(anchor)
            end = modified.index('\n}', modified.index(patch.CONTINUE, begin)+len(patch.CONTINUE))+2
            updated = modified[begin:end]
            assert updated == reference.replace(patch.TEMP, '').replace(patch.CUT, patch.CONTINUE)
        else:
            assert modified.replace(patch.INCLUDE,'').replace(patch.NEW,patch.OLD) == pristine
        for malformed in (pristine.replace(anchor, anchor+' '), pristine.replace(anchor, ''),
                          patch.INCLUDE + pristine, modified.replace(patch.INCLUDE, ''),
                          modified.replace('fable2::lua::M1', 'missing_')):
            try:
                patch.transform(malformed, unit)
            except ValueError:
                continue
            raise AssertionError(f'Unexpected revision accepted in {unit}')

    def read(path):
        return virtual[path.name]

    def write(path, data):
        virtual[path.name] = data
        return len(data)

    with replace_method.object(Path, 'read_bytes', read), replace_method.object(Path, 'write_bytes', write):
        key = 'fable_2_recomp.233.cpp'
        clean = virtual.copy()
        virtual[key] = b''
        broken = virtual.copy()
        try:
            patch.apply(gen)
        except ValueError:
            pass
        else:
            raise AssertionError('Bad final unit accepted')
        assert virtual == broken
        virtual.update(clean)
        assert patch.apply(gen) == 4 and patch.apply(gen) == 0
        assert all(data.count(b'\n') == data.count(b'\r\n') for data in virtual.values())
        patched = virtual.copy()
        virtual[key] = clean[key]
        assert patch.apply(gen) == 1 and virtual == patched
        assert patch.restore(gen) == 4 and patch.restore(gen) == 0
        assert virtual == clean
    return reference, updated


def main():
    if not __debug__:
        raise RuntimeError('Assertions required')
    build_root = Path(os.environ['FABLE2_TOOL_ROOT']).resolve()
    gen = Path(os.environ.get('FABLE2_GENERATED', REPO / 'generated/default'))
    reference, updated = check_sources(gen)
    sdk = build_root / 'Recomp/out/tooling/runtime-sdk/win-amd64/include'
    vc = build_root / 'vctools'
    kit = build_root / 'winsdk'
    version = '10.0.26100.0'
    inc = kit / 'Include' / version
    lib = kit / 'Lib' / version
    compiler = build_root / 'llvm/bin/clang++.exe'
    env = os.environ.copy()
    env['INCLUDE'] = os.pathsep.join(map(str, (vc / 'include', inc / 'ucrt',
                                             inc / 'shared', inc / 'um', inc / 'winrt')))
    env['LIB'] = os.pathsep.join(map(str, (vc / 'lib/x64', lib / 'ucrt/x64', lib / 'um/x64')))
    env['PATH'] = str(compiler.parent) + os.pathsep + env['PATH']
    source = (HERE / 'm1_lua_array_check.cpp').read_text(encoding='utf-8')
    assert source.count('// BASELINE') == 1 and source.count('// UPDATED')==1
    source = source.replace('// BASELINE', reference).replace('// UPDATED', updated)
    print('PASS 3 sites + continuation, roundtrip, incremental regeneration and malformed-input rejection',
          flush=True)
    with tempfile.TemporaryDirectory(dir=env['TEMP']) as directory:
        exe = Path(directory) / 'check.exe'
        for flags in ([], ['-DTEST_OVERRIDE'], ['-DFABLE2_DISABLE_NATIVE_ARRAY']):
            command = [compiler, '-x', 'c++', '-', '-fuse-ld=lld-link', '-fms-compatibility-version=19.44',
                       '-std=gnu++23', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DSPDLOG_COMPILED_LIB',
                       '-DSPDLOG_FMT_EXTERNAL', '-O2', '-msse4.1', '-I'+str(REPO/'src'), '-I'+str(gen),
                       '-isystem', str(sdk), *flags, '-o', exe]
            print('Routing', flags or ['direct + dynamic tracing'], flush=True)
            subprocess.run(command, cwd=directory, env=env, input=source.encode(), check=True)
            subprocess.run([exe], cwd=directory, env=env, check=True)


if __name__ == '__main__':
    main()
