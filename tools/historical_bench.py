"""Reproduce the historical C++ parser/buffer benchmark in a temporary tree.

The historical API requires open() before write(); GPU rendering stays disabled.
The terminal's startup bridge output is outside the timed interval and filtered.
Linux usage: python3 tools/historical_bench.py --json-source path/to/json
"""
import argparse
import pathlib
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--revision', default='4197d24163e5b821b9a44296f374075b3a262413')
parser.add_argument('--cxx', default='clang++-22')
parser.add_argument('--json-source')
args = parser.parse_args()
root = pathlib.Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix='esc-historical-') as tmp:
    work = pathlib.Path(tmp)
    archive = work / 'source.tar'
    with archive.open('wb') as file:
        subprocess.run(['git', 'archive', args.revision], cwd=root, stdout=file, check=True)
    source = work / 'source'
    source.mkdir()
    subprocess.run(['tar', '-xf', str(archive), '-C', str(source)], check=True)
    header = next(source.glob('include/*/terminal.h'))
    namespace = re.search(r'namespace\s+(\w+)\s*\{', header.read_text()).group(1)
    configure = ['cmake', '-S', str(source), '-B', str(work / 'build'),
                 '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_CXX_COMPILER=' + args.cxx,
                 '-D' + namespace.upper() + '_BUILD_TESTS=ON']
    if args.json_source:
        configure += ['-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=' + str(pathlib.Path(args.json_source).resolve())]
    subprocess.run(configure, check=True)
    subprocess.run(['cmake', '--build', str(work / 'build'), '-j4'], check=True)
    # This revision predates CTest registration; run its test binary directly.
    tests = next((work / 'build/test').glob('*_tests'))
    subprocess.run([str(tests)], check=True)
    shim = f'''#include "{header.relative_to(source / 'include')}"
using esc_options = {namespace}::TerminalOptions;
using esc_terminal = {namespace}::Terminal;
static void esc_options_default(esc_options* o) {{ *o=esc_options{{}}; o->gpu_acceleration=false; }}
static esc_terminal* esc_terminal_create(const esc_options* o) {{ auto* t=new esc_terminal(*o);t->open("");return t; }}
static void esc_terminal_destroy(esc_terminal* t) {{ delete t; }}
static void esc_terminal_write(esc_terminal* t,const uint8_t* p,size_t n) {{ t->write(reinterpret_cast<const char*>(p),n); }}
'''
    bench = work / 'benchmark.cpp'
    bench.write_text((root / 'test/perf_smoke.c').read_text().replace('#include "escapade/escapade.h"', shim))
    library = next((work / 'build/src').glob('lib*core.a'))
    subprocess.run([args.cxx, '-O3', '-std=c++17', '-I' + str(source / 'include'),
                    str(bench), str(library), '-lOpenGL', '-o', str(work / 'benchmark')], check=True)
    result = subprocess.run([str(work / 'benchmark')], capture_output=True, text=True, check=True)
    for line in (result.stderr + result.stdout).splitlines():
        if line.startswith('  iter ') or line.startswith('perf_smoke:'):
            print(line)
