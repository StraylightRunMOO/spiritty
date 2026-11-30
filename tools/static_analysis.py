"""Run Clang's path-sensitive analyzer on every maintained C core file."""
import json,pathlib,shlex,subprocess,sys
build=pathlib.Path(sys.argv[1]).resolve();root=pathlib.Path(__file__).resolve().parent.parent
failures=0
for entry in json.loads((build/'compile_commands.json').read_text()):
 source=pathlib.Path(entry['file']).resolve()
 if source.parent!=root/'src':continue
 args=entry.get('arguments') or shlex.split(entry['command'])
 command=['clang-22' if pathlib.Path('/usr/bin/clang-22').exists() else 'clang']
 skip=False
 for arg in args[1:]:
  if skip:skip=False;continue
  if arg=='-o':skip=True;continue
  if arg in ['-c','-pg','-Werror']:continue
  command.append(arg)
 command+=['--analyze','-Xanalyzer','-analyzer-output=text','-Xanalyzer','-analyzer-checker=core,unix,security.ArrayBound,security.FloatLoopCounter,security.insecureAPI.UncheckedReturn,deadcode']
 result=subprocess.run(command,cwd=entry['directory'],capture_output=True,text=True)
 print(result.stdout+result.stderr,end='')
 if result.returncode or any('warning:' in line and str(root/'src') in line for line in result.stderr.splitlines()):failures+=1
sys.exit(bool(failures))
