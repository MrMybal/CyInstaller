"""HTTPS GitHub fixture for native package tests, in a private mount/network namespace.

Uses the production HTTPS release transport. It never weakens certificate checks,
changes the host's trust store, or exposes a publisher APT repository.
"""
import http.server
import json
import os
from pathlib import Path
import ssl
import subprocess
import threading
import urllib.parse


class GitHubFixture:
    def __init__(self, work, releases, repository):
        self.work = Path(work)
        self.root = (Path(releases) / repository).resolve()
        self.repository = repository
        self.offline = False
        self.requests = []
        subprocess.run(['/usr/sbin/ip', 'link', 'set', 'lo', 'up'], check=True)
        subprocess.run(['mount', '-t', 'tmpfs', '-o', 'nosuid,nodev,mode=0755', 'tmpfs', '/run'], check=True)
        key, certificate = self.work / 'https.key', self.work / 'https.crt'
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1',
                        '-subj', '/CN=github.com', '-addext', 'subjectAltName=DNS:github.com,DNS:api.github.com',
                        '-addext', 'basicConstraints=critical,CA:TRUE', '-keyout', str(key), '-out', str(certificate)],
                       check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        os.chmod(key, 0o600)
        # This class is used only after the test re-execs through unshare. Bind mounts
        # retain the real system files untouched and disappear with the namespace.
        hosts = self.work / 'hosts'
        hosts.write_bytes(Path('/etc/hosts').read_bytes() + b'\n127.0.0.1 github.com api.github.com\n')
        bundle = self.work / 'ca-certificates.crt'
        bundle.write_bytes(Path('/etc/ssl/certs/ca-certificates.crt').read_bytes() + b'\n' + certificate.read_bytes())
        for source, destination in [(hosts, '/etc/hosts'), (bundle, '/etc/ssl/certs/ca-certificates.crt')]:
            subprocess.run(['mount', '--bind', str(source), destination], check=True)
        fixture = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                fixture.requests.append((self.headers.get('Host', ''), self.path))
                if fixture.offline:
                    self.send_error(503, 'fixture offline')
                    return
                path = urllib.parse.unquote(urllib.parse.urlsplit(self.path).path)
                if path == '/repos/' + repository + '/releases':
                    body = json.dumps([{'tag_name': p.name, 'draft': False, 'prerelease': False}
                                       for p in sorted(fixture.root.iterdir(), reverse=True) if p.is_dir()]).encode()
                    self.send_response(200)
                    self.send_header('Content-Type', 'application/json')
                else:
                    prefix = '/' + repository + '/releases/download/'
                    latest = '/' + repository + '/releases/latest/download/'
                    if path.startswith(latest):
                        tag = sorted(p for p in fixture.root.iterdir() if p.is_dir())[-1].name
                        candidate = (fixture.root / tag / path[len(latest):]).resolve()
                    else:
                        candidate = (fixture.root / path[len(prefix):]).resolve() if path.startswith(prefix) else None
                    if candidate is None or not candidate.is_relative_to(fixture.root) or not candidate.is_file():
                        self.send_error(404)
                        return
                    body = candidate.read_bytes()
                    self.send_response(200)
                    self.send_header('Content-Type', 'application/octet-stream')
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 443), Handler)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(certificate, key)
        self.server.socket = context.wrap_socket(self.server.socket, server_side=True)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()

    def close(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=3)
