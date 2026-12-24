# app-files.py <created app>: an app the way git leaves it on Windows, every line ending in \r\n.
# `one check` passes, names the app's own mistakes with / paths and leaves packages' source alone,
# and `one build` still works
import json, os, subprocess, sys

app = os.path.abspath(sys.argv[1])
windows = os.name == 'nt'
one = os.path.join(os.environ['ONE_CLI_PREFIX'], 'bin', 'one.exe' if windows else 'one')
failed = 0


def report(ok, text, detail=''):
    global failed
    failed += not ok
    print('FILES', 'PASS' if ok else 'FAIL', text, flush=True)
    if not ok:
        for line in detail.strip().splitlines()[-25:]:
            print('FILES  ', line, flush=True)


def run(*args):
    result = subprocess.run([one, *args], cwd=app, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding='utf8', errors='replace', timeout=150)
    return result.returncode, result.stdout


def write(path, text):
    path = os.path.join(app, *path.split('/'))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', newline='\r\n') as file:
        file.write(text)


changed = 0
for directory, folders, files in os.walk(app):
    folders[:] = [name for name in folders if name not in ('node_modules', '.one', 'dist', '.git')]
    for name in files:
        if name.endswith(('.ts', '.tsx', '.css', '.json', '.md', '.mdx')):
            path = os.path.join(directory, name)
            with open(path, newline='') as file:
                text = file.read()
            with open(path, 'w', newline='') as file:
                file.write(text.replace('\r\n', '\n').replace('\n', '\r\n'))
            changed += 1
code, output = run('check')
report(code == 0, f'one check passes with {changed} files in CRLF', output)
code, output = run('build')
report(code == 0, 'one build works with them', output)

write('node_modules/ships-source/package.json', json.dumps({'name': 'ships-source', 'version': '1.0.0', 'main': 'index.ts'}))
write('node_modules/ships-source/index.ts', "export const packageMistake: number = 'not a number'\n")
write('features/mistakes/own.ts', "import { packageMistake } from 'ships-source'\n\nexport const ownMistake: string = packageMistake\n")
code, output = run('check')
report(code != 0 and 'features/mistakes/own.ts' in output, "one check names the app's own mistake", f'exit {code}\n{output}')
report('ships-source' not in output.replace("'ships-source'", '') and 'index.ts' not in output, "one check leaves a package's source alone", output)
write('features/mistakes/browser.ts', "import 'client-only'\n\nexport const browserValue = 1\n")
write('features/mistakes/server.ts', "import 'server-only'\nimport { browserValue } from './browser'\n\nexport const serverValue = browserValue\n")
code, output = run('check', '--no-types')
report('client-import' in output and 'features/mistakes/server.ts:2' in output,
       'one check follows an import to the file it names', f'exit {code}\n{output}')
print('FILES check says:', ' | '.join(line.strip() for line in output.strip().splitlines())[:700])
print('FILES failed:', failed)
sys.exit(bool(failed))
