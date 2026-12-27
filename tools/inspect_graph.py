#!/usr/bin/env python3
"""Small local bridge to the graph inspector's line-oriented debug target."""
import argparse
import json
import secrets
import subprocess
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path


class Target:
    def __init__(self, executable):
        self.child = subprocess.Popen([executable, "--debug"], stdin=subprocess.PIPE,
                                      stdout=subprocess.PIPE, text=True, encoding="utf-8")
        self.initial = self.read()

    def read(self):
        line = self.child.stdout.readline()
        if not line:
            raise RuntimeError("debug target closed")
        if line.startswith("! "):
            raise ValueError(line[2:].strip())
        return json.loads(line)

    def send(self, command):
        if len(command) > 2048 or '\n' in command or '\r' in command or '\0' in command:
            raise ValueError("invalid command")
        self.child.stdin.write(command + "\n")
        self.child.stdin.flush()
        return self.read()

    def close(self):
        self.child.stdin.close()
        self.child.wait(timeout=5)


def page(history, token):
    source = Path(__file__).with_name("inspector.html").read_text(encoding="utf-8")
    payload = json.dumps(dict(history=history, token=token), ensure_ascii=True).replace("<", "\\u003c")
    return source.replace("/*BOOT*/null", payload).encode()


def main():
    cli = argparse.ArgumentParser()
    cli.add_argument("target", nargs="?", default="build/flow_cpp")
    cli.add_argument("--port", type=int, default=0)
    cli.add_argument("--export", type=Path, help="write an offline interactive example")
    args = cli.parse_args()
    target = Target(args.target)
    history = [target.initial]
    try:
        for key in ["left/plus", "right/plus", "reset", "left/plus", "left/plus"]:
            history.append(target.send("invoke "+key))
        if args.export:
            args.export.write_bytes(page(history, ""))
            return
        token = secrets.token_hex(16)

        class Handler(BaseHTTPRequestHandler):
            def reply(self, status, mime, body):
                self.send_response(status)
                self.send_header("Content-Type", mime+"; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.send_header("Cache-Control", "no-store")
                self.send_header("X-Frame-Options", "DENY")
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                if self.path != "/" or self.headers.get("Host") != host:
                    self.send_error(404)
                    return
                self.reply(200, "text/html", page(history, token))

            def do_POST(self):
                if (self.path != "/command" or self.headers.get("Host") != host
                        or self.headers.get("X-Tessel") != token):
                    self.send_error(403)
                    return
                try:
                    size = int(self.headers.get("Content-Length", "0"))
                    if not 0 < size <= 2048:
                        raise ValueError("invalid request length")
                    cmd = self.rfile.read(size).decode()
                    result = target.send(cmd)
                    if not cmd.startswith("preview "):
                        history.append(result)
                        del history[:-128]
                    self.reply(200, "application/json", json.dumps(result).encode())
                except (ValueError, RuntimeError) as error:
                    self.reply(400, "text/plain", str(error).encode())

        with HTTPServer(("127.0.0.1", args.port), Handler) as server:
            host = f"127.0.0.1:{server.server_port}"
            print(f"http://{host}/", flush=True)
            server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        target.close()


if __name__ == "__main__":
    main()
