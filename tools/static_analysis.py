"""Run Clang's path-sensitive analyzer on every maintained C core file."""
import json,pathlib,shlex,subprocess,sys
build=pathlib.Path(sys.argv[1]).resolve();root=pathlib.Path(__file__).resolve().parent.parent
compiler = 'clang-22' if pathlib.Path('/usr/bin/clang-22').exists() else 'clang'
# Checker names vary between supported Clang releases (including CI's distro
# compiler). Always run the stable groups; enable extra security checks when
# that compiler provides them.
help_text = subprocess.check_output([compiler, '-cc1', '-analyzer-checker-help'], text=True)
available = {line.split()[0] for line in help_text.splitlines() if line.split()}
checkers = ['core', 'unix', 'deadcode']
for checker in ('security.ArrayBound', 'security.FloatLoopCounter',
                'security.insecureAPI.UncheckedReturn'):
 if checker in available: checkers.append(checker)
print('Analyzer checkers: ' + ','.join(checkers), flush=True)
failures=0
for entry in json.loads((build/'compile_commands.json').read_text()):
 source=pathlib.Path(entry['file']).resolve()
 if source.parent!=root/'src':continue
 args=entry.get('arguments') or shlex.split(entry['command'])
 command=[compiler]
 skip=False
 for arg in args[1:]:
  if skip:skip=False;continue
  if arg=='-o':skip=True;continue
  if arg in ['-c','-pg','-Werror']:continue
  command.append(arg)
 command+=['--analyze','-Xanalyzer','-analyzer-output=text','-Xanalyzer','-analyzer-checker='+','.join(checkers)]
 result=subprocess.run(command,cwd=entry['directory'],capture_output=True,text=True)
 print(result.stdout+result.stderr,end='')
 if result.returncode or any('warning:' in line and str(root/'src') in line for line in result.stderr.splitlines()):failures+=1
sys.exit(bool(failures))
