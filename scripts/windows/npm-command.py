# npm-command.py <framework tarball> <new directory>: the npm package's `one` command, with One
# installed under ONE_CLI_PREFIX: arguments, exit codes, a missing One, and ctrl-c in a terminal
import json, os, subprocess, sys, time, urllib.request

tarball, work = map(os.path.abspath, sys.argv[1:])
windows = os.name == 'nt'
port = os.environ.get('NPM_PORT', '48760')
app = os.path.join(work, 'app')
one = os.path.join(os.environ['ONE_CLI_PREFIX'], 'bin', 'one.exe' if windows else 'one')
failed = 0


def report(ok, text, detail=''):
    global failed
    failed += not ok
    print('NPM', 'PASS' if ok else 'FAIL', text, flush=True)
    if not ok:
        for line in detail.strip().splitlines()[-15:]:
            print('NPM  ', line, flush=True)


def run(command, **env):
    result = subprocess.run(command, cwd=app, shell=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            encoding='utf8', errors='replace', timeout=240, env={**os.environ, **env})
    return result.returncode, result.stdout


def processes():
    # everything started for this app names its port or its folder
    if windows:
        command = ['powershell', '-NoProfile', '-Command',
                   'Get-CimInstance Win32_Process | ForEach-Object { "$($_.ProcessId) $($_.CommandLine)" }']
    else:
        command = ['ps', '-axwwo', 'pid=,command=']
    text = subprocess.run(command, capture_output=True, encoding='utf8', errors='replace').stdout
    return [line.strip() for line in text.splitlines()
            if (port in line or app in line) and 'npm-command.py' not in line]


def serving():
    try:
        return urllib.request.urlopen(f'http://localhost:{port}/', timeout=2).status == 200
    except Exception:
        return False


def start(command, shell):
    if windows:
        import ctypes
        kernel = ctypes.WinDLL('kernel32', use_last_error=True)
        process = subprocess.Popen(shell + [command], cwd=app, creationflags=subprocess.CREATE_NEW_CONSOLE)

        def interrupt():
            # ctrl-c reaches every process on a console, so join the app's for a moment
            kernel.FreeConsole()
            if not kernel.AttachConsole(process.pid):
                raise OSError(f'no console to interrupt: {ctypes.get_last_error()}')
            kernel.SetConsoleCtrlHandler(None, True)
            kernel.GenerateConsoleCtrlEvent(0, 0)
            time.sleep(0.5)
            kernel.FreeConsole()
            kernel.AttachConsole(-1)
            kernel.SetConsoleCtrlHandler(None, False)

        return interrupt, lambda: process.poll() is None
    import pty
    pid, terminal = pty.fork()
    if pid == 0:
        os.chdir(app)
        os.execvp('sh', ['sh', '-c', command])
    os.set_blocking(terminal, False)
    gone = []

    def alive():
        try:
            while os.read(terminal, 65536):
                pass
        except OSError:
            pass
        if not gone and os.waitpid(pid, os.WNOHANG)[0]:
            gone.append(True)
        return not gone

    return lambda: os.write(terminal, b'\x03'), alive


# cmd asks "Terminate batch job (Y/N)?" after ctrl-c in any npm script, so use powershell on Windows
def ctrl_c(command, shell=('powershell', '-NoProfile', '-Command')):
    interrupt, alive = start(command, list(shell))
    began = time.time()
    while time.time() - began < 60 and alive() and not serving():
        time.sleep(0.2)
    ready, before = serving(), processes()
    interrupt()
    began = time.time()
    while time.time() - began < 15 and (alive() or processes()):
        time.sleep(0.3)
    left = processes()
    report(ready and bool(before) and not alive() and not left,
           f'ctrl-c ends {command} in {time.time() - began:.1f} s with nothing left running',
           f'served {ready}, still alive {alive()}\nbefore: {before}\nleft: {left}')
    for line in left:
        pid = line.split()[0]
        subprocess.run(['taskkill', '/F', '/PID', pid] if windows else ['kill', '-9', pid])


os.makedirs(work)
subprocess.run([one, 'create', app, '--framework', 'file:' + tarball.replace('\\', '/')], check=True)
path = os.path.join(app, 'package.json')
with open(path) as file:
    manifest = json.load(file)
manifest['scripts'].update(version='one --version', bad='one nonsense', dev=f'one dev --port {port}', plain='node plain.js')
with open(path, 'w') as file:
    json.dump(manifest, file)
code, output = run('npm install --no-audit --no-fund')
report(code == 0, 'npm install', output)

version = subprocess.run([one, '--version'], capture_output=True, encoding='utf8').stdout.strip()
for command in ('npm run version', 'npx one --version', 'bun run version'):
    code, output = run(command)
    report(code == 0 and version in output, f'{command} prints {version}', output)
direct = subprocess.run([one, 'nonsense'], cwd=app, capture_output=True).returncode
for command in ('npm run bad', 'npx one nonsense', 'bun run bad'):
    code, output = run(command)
    report(code == direct != 0, f'{command} exits {direct}', f'exit {code}\n{output}')
code, output = run('npm run version', ONE_CLI_PREFIX=os.path.join(work, 'nothing here'))
report(code != 0 and 'One CLI not found at' in output and ('install.ps1' if windows else 'install.sh') in output,
       'a missing One says how to install it', output)
if windows:
    # the control: an npm script with no One in it, in cmd
    with open(os.path.join(app, 'plain.js'), 'w') as file:
        file.write(f"import http from 'node:http'; http.createServer((_, r) => r.end('plain')).listen({port})")
    interrupt, alive = start('npm run plain', ['cmd', '/c'])
    while not serving():
        time.sleep(0.2)
    interrupt()
    time.sleep(5)
    print('NPM NOTE a plain node server in cmd: served', serving(), 'and cmd still waiting', alive(), flush=True)
    for line in processes():
        subprocess.run(['taskkill', '/F', '/T', '/PID', line.split()[0]])
for command in ('npm run dev', f'npx one dev --port {port}', 'bun run dev'):
    ctrl_c(command)
print('NPM failed:', failed)
sys.exit(bool(failed))
