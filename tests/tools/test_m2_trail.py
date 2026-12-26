"""Compare translated particle loops with native prefixes using actual shared views.

The private generated snippets are read from the local tree, checked by hash
and passed to clang on stdin. The driver requires Windows and AVX2.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from hashlib import sha256

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]

LOOPS = [
    (169, '82A07498', 'linear', 'Linear48',
     '48312d8b366dcbb7c1f9a684003f05417f787acd623c6563a3caa4273d659c46'),
    (292, '82A07F20', 'ring32', 'Ring32',
     '67c3745a9592e1ed2b3adcbb276551017b3898c0be9301fe1b9db31a46ce06a3'),
    (257, '82A08870', 'ring96', 'Ring96',
     '2721814af54734a0cfbfef0afb1fb5b42a72aa55b5dda0abc781db0d31e0984b'),
]


def translated(gen, unit, va, name, layout, signature):
    path = gen / f'fable_2_recomp.{unit}.cpp'
    text = path.read_text(encoding='utf-8')
    start = text.index(f'loc_{va}:')
    back = f'goto loc_{va};'
    loop = text[start:text.index(back, start)+len(back)]
    if sha256(loop.encode()).hexdigest() != signature:
        raise ValueError(f'Unreviewed particle update loop {va}')
    return f"""
static void {name}(PPCContext& __restrict ctx, uint8_t* base, bool native) {{
  REX_FUNC_PROLOGUE();
  PPCXERRegister xer{{}};
  PPCCRRegister cr6{{}};
  PPCRegister temp{{}};
  uint32_t ea{{}};
  if (native) {{
    Advance<{layout}>(ctx, base);
    prefixes += ctx.r11.u64 != 16;
  }}
  {loop}
}}
"""


def main():
    if not __debug__:
        raise RuntimeError('Assertions required')
    build_root = Path(os.environ['FABLE2_TOOL_ROOT']).resolve()
    gen = Path(os.environ.get('FABLE2_GENERATED', REPO / 'generated/default'))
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
    source = (HERE / 'm2_trail_check.cpp').read_text(encoding='utf-8')
    assert source.count('// GENERATED_LOOPS') == 1
    source = source.replace('// GENERATED_LOOPS', '\n'.join(translated(gen,*r) for r in LOOPS))
    with tempfile.TemporaryDirectory(dir=env['TEMP']) as directory:
        exe = Path(directory) / 'check.exe'
        command = [compiler, '-x', 'c++', '-', '-fuse-ld=lld-link', '-fms-compatibility-version=19.44',
                   '-std=gnu++23', '-DNOMINMAX', '-DWIN32_LEAN_AND_MEAN', '-DSPDLOG_COMPILED_LIB',
                   '-DSPDLOG_FMT_EXTERNAL', '-O2', '-mavx2', '-ffp-contract=off', '-I'+str(REPO/'src'), '-I'+str(gen),
                   '-isystem', str(sdk), '-o', exe]
        subprocess.run(command, cwd=directory, env=env, input=source.encode(), check=True)
        subprocess.run([exe], cwd=directory, env=env, check=True)


if __name__ == '__main__':
    main()
