"""Runs the wasm build in headless Chrome through its debugging pipe; needs nothing but Chrome itself."""
import base64
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'scripts'))
import serve  # noqa: E402


class Page:
    def __init__(self, folder):
        chrome = next((c for c in ('google-chrome', 'chromium', 'chromium-browser', 'chrome') if shutil.which(c)), None)
        if not chrome:
            raise FileNotFoundError('Chrome')
        self.server = serve.server(0, folder)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.profile = tempfile.mkdtemp()
        to_chrome, self.out = os.pipe()
        self.inp, from_chrome = os.pipe()
        # Chrome reads commands from descriptor 3 and answers on 4.
        self.chrome = subprocess.Popen(
            ['sh', '-c', f'exec "$@" 3<&{to_chrome} 4>&{from_chrome}', 'sh', chrome, '--headless=new', '--remote-debugging-pipe', '--no-first-run',
             '--autoplay-policy=no-user-gesture-required', '--mute-audio', '--enable-unsafe-swiftshader', '--window-size=1280,800', '--user-data-dir=' + self.profile, 'about:blank'],
            pass_fds=(to_chrome, from_chrome), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.close(to_chrome)
        os.close(from_chrome)
        self.next, self.rest, self.session, self.log = 0, b'', None, []
        target = [t for t in self.call('Target.getTargets')['targetInfos'] if t['type'] == 'page'][0]['targetId']
        self.session = self.call('Target.attachToTarget', targetId=target, flatten=True)['sessionId']
        self.call('Runtime.enable')
        self.call('Page.enable')
        self.call('Page.navigate', url=f'http://127.0.0.1:{self.server.server_port}/')

    def call(self, method, **params):
        self.next += 1
        message = {'id': self.next, 'method': method, 'params': params}
        if self.session:
            message['sessionId'] = self.session
        data = json.dumps(message).encode() + b'\0'
        while data:
            data = data[os.write(self.out, data):]
        while True:
            while b'\0' not in self.rest:
                got = os.read(self.inp, 1 << 20)
                if not got:
                    raise RuntimeError('Chrome stopped')
                self.rest += got
            line, self.rest = self.rest.split(b'\0', 1)
            answer = json.loads(line)
            if answer.get('method') == 'Runtime.consoleAPICalled':
                self.log.append(' '.join(str(a.get('value', a.get('description'))) for a in answer['params']['args']))
            if answer.get('method') == 'Runtime.exceptionThrown':
                self.log.append('exception: ' + json.dumps(answer['params']['exceptionDetails'])[:500])
            if answer.get('id') == self.next:
                if 'error' in answer:
                    raise RuntimeError(f'{method}: {answer["error"]}')
                return answer['result']

    def js(self, code):
        result = self.call('Runtime.evaluate', expression=code, awaitPromise=True, returnByValue=True)
        if 'exceptionDetails' in result:
            raise RuntimeError(json.dumps(result['exceptionDetails'])[:600])
        return result['result'].get('value')

    def wait(self, code, seconds):
        end = time.time() + seconds
        while time.time() < end:
            if self.js(code):
                return
            time.sleep(0.2)
        raise TimeoutError(f'{code}; the page says: {self.js("document.body.innerText")}; log: {self.log[-5:]}')

    def install(self, game):
        """Give the page the game the way a player does, through its folder picker."""
        self.wait('!!window.jazzPage', 60)
        node = self.call('Runtime.evaluate', expression='document.getElementById("files")')['result']['objectId']
        self.call('DOM.setFileInputFiles', files=[game], objectId=node)
        self.wait('!document.getElementById("play").hidden', 300)    # JJ3 is 172 MB

    def close(self):
        self.chrome.terminate()
        self.chrome.wait()
        self.server.shutdown()
        shutil.rmtree(self.profile, ignore_errors=True)


def seed(page, host, there):
    """Copy the files under host into the page's file system at there, as the other targets find them in their save folder."""
    for root, _, files in os.walk(host):
        rel = os.path.relpath(root, host)
        target = there if rel == '.' else f'{there}/{rel}'
        page.js(f'(p => {{ if (!jazzPage.FS.analyzePath(p).exists) jazzPage.FS.mkdir(p); }})({json.dumps(target)})')
        for name in files:
            with open(os.path.join(root, name), 'rb') as f:
                data = base64.b64encode(f.read()).decode()
            page.js(f'jazzPage.FS.writeFile({json.dumps(target + "/" + name)}, Uint8Array.from(atob("{data}"), c => c.charCodeAt(0)))')


def play(folder, game, out, args):
    try:
        page = Page(folder)
    except FileNotFoundError as e:
        return None, f'needs {e}'
    try:
        page.install(game)
        page.js('["/jazz/out", "/jazz/out/save"].forEach(d => jazzPage.FS.mkdir(d))')
        seed(page, os.path.join(out, 'save'), '/jazz/out/save')
        page.js(f'setTimeout(() => jazzPage.start([...{json.dumps(args)}, jazzPage.GAME]), 0)')
        page.wait('window.jazzExit !== undefined', 1800)
        for name in page.js('jazzPage.FS.readdir("/jazz/out").filter(n => n.includes("."))'):
            if name in ('.', '..'):
                continue
            data = page.js('new Promise(done => { const r = new FileReader(); r.onload = () => done(r.result.split(",")[1]);'
                           f' r.readAsDataURL(new Blob([jazzPage.FS.readFile("/jazz/out/{os.path.basename(name)}")])); }})')
            with open(os.path.join(out, os.path.basename(name)), 'wb') as f:
                f.write(base64.b64decode(data or ''))
        code = page.js('window.jazzExit')
        return (out, None) if code == 0 else (None, f'stopped with {code}: {page.log[-5:]}')
    except (RuntimeError, TimeoutError) as e:
        return None, str(e)
    finally:
        page.close()
