"""Verify the M1 collision transformer and compare it with a local generated PPC leaf.

No game starts or timing measurements. The private generated function is supplied
to the compiler on stdin and is never embedded in the portable test files.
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
import m1_collision as patch


def check_sources(gen):
    virtual = {}
    for record in (patch.LEAF, *patch.CALLERS):
        unit, address, _ = record
        text = (gen / f'fable_2_recomp.{unit}.cpp').read_text(encoding='utf-8')
        verified = patch.transform(text, record)
        if patch.NEW in text:
            text = verified.replace(patch.INCLUDE, '').replace(patch.NEW, patch.OLD)
        virtual[f'fable_2_recomp.{unit}.cpp'] = text.replace('\n', '\r\n').encode()
        out = patch.transform(text, record)
        if record == patch.LEAF:
            assert text == out
            _, _, reference = patch.section(text, address)
        else:
            assert out != text and out.replace(patch.INCLUDE, '').replace(patch.NEW, patch.OLD) == text
            assert patch.transform(out, record) == out
        start, end, body = patch.section(text, address)
        for malformed in (text[:start] + body.replace('{', '{ ', 1) + text[end:],
                          text[:start] + text[end:], patch.INCLUDE + text):
            try:
                patch.transform(malformed, record)
            except ValueError:
                continue
            raise AssertionError(f'Unexpected revision accepted in {address}')
    # Exercise complete preflight and idempotence in memory. An invalid final
    # input must not leave the five earlier units in a partially patched state.
    def read(path):
        return virtual[path.name]

    def write(path, data):
        virtual[path.name] = data
        return len(data)

    with replace_method.object(Path, 'read_bytes', read), replace_method.object(Path, 'write_bytes', write):
        key = f'fable_2_recomp.{patch.CALLERS[-1][0]}.cpp'
        clean = virtual.copy()
        virtual[key] = b''
        broken = virtual.copy()
        try:
            patch.apply(gen)
        except ValueError:
            pass
        else:
            raise AssertionError('Bad final caller accepted')
        assert virtual == broken
        virtual.update(clean)
        assert patch.apply(gen) == 6 and patch.apply(gen) == 0
        assert all(data.count(b'\n') == data.count(b'\r\n') for data in virtual.values())
    return reference


def main():
    if not __debug__:
        raise RuntimeError('Assertions required')
    build_root = Path(os.environ['FABLE2_TOOL_ROOT']).resolve()
    gen = Path(os.environ.get('FABLE2_GENERATED', REPO / 'generated/default'))
    reference = check_sources(gen)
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
    source = (HERE / 'm1_collision_check.cpp').read_text(encoding='utf-8')
    assert source.count('// LOCAL_REFERENCE') == 1
    source = source.replace('// LOCAL_REFERENCE', reference)
    print('PASS 6 direct call sites, original leaf, idempotency and malformed-input rejection',
          flush=True)
    with tempfile.TemporaryDirectory(dir=env['TEMP']) as directory:
        exe = Path(directory) / 'check.exe'
        for flags in ([], ['-DTEST_OVERRIDE'], ['-DFABLE2_DISABLE_NATIVE_COLLISION']):
            command = [compiler, '-x', 'c++', '-', '-fuse-ld=lld-link', '-fms-compatibility-version=19.44',
                       '-std=gnu++23', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DSPDLOG_COMPILED_LIB',
                       '-DSPDLOG_FMT_EXTERNAL', '-O2', '-msse4.1', '-I'+str(REPO/'src'), '-I'+str(gen),
                       '-isystem', str(sdk), *flags, '-o', exe]
            print('Routing', flags or ['direct + dynamic tracing'], flush=True)
            subprocess.run(command, cwd=directory, env=env, input=source.encode(), check=True)
            subprocess.run([exe], cwd=directory, env=env, check=True)


if __name__ == '__main__':
    main()
