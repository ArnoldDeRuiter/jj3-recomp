#!/usr/bin/env python3
"""Serve build/wasm/ to this machine only, with the headers WebAssembly threads need. Usage: serve.py [port]"""
import functools
import http.server
import os
import sys

FOLDER = os.environ.get('BUILD_DIR') or os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'build', 'wasm')
SERVED = ('index.html', 'edition.js', 'page.js', 'jazz.js', 'jazz.wasm')


class Handler(http.server.SimpleHTTPRequestHandler):
    def end_headers(self):
        self.send_header('Cross-Origin-Opener-Policy', 'same-origin')
        self.send_header('Cross-Origin-Embedder-Policy', 'require-corp')
        self.send_header('Cache-Control', 'no-cache')
        super().end_headers()

    def send_head(self):
        name = self.path.split('?')[0].lstrip('/') or 'index.html'
        if name not in SERVED:
            self.send_error(404)
            return None
        return super().send_head()

    def log_message(self, *args):
        pass


def server(port, folder=FOLDER):
    return http.server.ThreadingHTTPServer(('127.0.0.1', port), functools.partial(Handler, directory=folder))


if __name__ == '__main__':
    with server(int(sys.argv[1]) if len(sys.argv) > 1 else 8000) as s:
        print(f'http://127.0.0.1:{s.server_port}/')
        try:
            s.serve_forever()
        except KeyboardInterrupt:
            pass
