"""How the app gets a file (app/update/fetchCurl.cpp, fetchWindows.cpp): a server of this test's own on this machine, with a certificate that is made here. update-https-tests.py UPDATE_TESTS

What counts here is who is believed, where a request may be sent on to, and what stands in it. On Windows nothing but the system's own certificates can be given to it, so there only the strangers and what is said over HTTP are tried."""
import http.server
import os
import shutil
import socket
import ssl
import subprocess
import sys
import tempfile
import threading

PROGRAM = sys.argv[1]
WINDOWS = os.name == "nt"
ALL, NO_CONNECTION, NOT_THERE, TOO_LARGE = "0", "1", "2", "3"
SAID = {"Connection": "Keep-Alive", "User-Agent": "KytyLink"} if WINDOWS else {"User-Agent": "KytyLink", "Accept": "*/*"}  # beside Host: nothing of who asks, with what and from where
failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print("FAILED line %d: %s" % (sys._getframe(1).f_lineno, what), flush=True)


for needed in ("openssl",) if WINDOWS else ("curl", "openssl"):
    if shutil.which(needed) is None:
        print("no " + needed)
        sys.exit(77)

work = tempfile.mkdtemp(prefix="kytylink-update-")


def certificate(name, host):
    subprocess.run(["openssl", "req", "-x509", "-newkey", "ec", "-pkeyopt", "ec_paramgen_curve:prime256v1", "-nodes", "-days", "2", "-subj", "/CN=" + host, "-addext", "subjectAltName=DNS:" + host,
                    "-keyout", "%s/%s.key" % (work, name), "-out", "%s/%s.pem" % (work, name)], check=True, capture_output=True)
    return "%s/%s" % (work, name)


asked = []


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def do_GET(self):
        asked.append((self.server.name, self.command, self.path, [(k, v) for k, v in self.headers.items()]))
        to = {"/moved": "/there", "/latest": "/moved", "/plain": "http://localhost:%d/there" % plain.server_address[1], "/other": "https://localhost:%d/there" % other.server_address[1],
              "/file": "file:///etc/hostname", "/around": "/around"}.get(self.path)
        body = b"" if to else b"the file"
        self.send_response(302 if to else 404 if self.path == "/nowhere" else 200)
        self.send_header("Set-Cookie", "who=you; Max-Age=99999; Path=/")
        self.send_header("Content-Length", str(len(body)))
        if to:
            self.send_header("Location", to)
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *ignored):
        pass


def serve(name, pair):
    server = http.server.ThreadingHTTPServer(("localhost", 0), Handler)
    server.name = name
    server.daemon_threads = True
    server.handle_error = lambda *ignored: None
    if pair:
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(pair + ".pem", pair + ".key")
        server.socket = context.wrap_socket(server.socket, server_side=True)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


try:
    good, strange, wrong_name = certificate("good", "localhost"), certificate("strange", "localhost"), certificate("name", "elsewhere.invalid")
    first, other, unnamed, plain = serve("first", good), serve("other", strange), serve("unnamed", wrong_name), serve("plain", None)

    # A home with all that could make curl say more, or trust more, than it should.
    home = work + "/home"
    os.makedirs(home + "/.config")
    for file in (home + "/.curlrc", home + "/.config/curlrc"):
        with open(file, "w") as f:
            f.write('insecure\nuser-agent = "somebody"\nheader = "X-Who: me"\ncookie-jar = "%s/cookies"\n' % home)
    environment = dict(os.environ) if WINDOWS else {"HOME": home, "PATH": os.environ["PATH"], "CURL_HOME": home, "SSL_CERT_FILE": strange + ".pem", "LANG": "de_DE.UTF-8", "LD_PRELOAD": ""}

    def get(server, path, trusts=good + ".pem", most="1000"):
        del asked[:]
        words = [PROGRAM, "fetch-plain" if server is plain else "fetch", "%s://localhost:%d%s" % ("http" if server is plain else "https", server.server_address[1], path), most] + ([trusts] if trusts else [])
        said = subprocess.run(words, env=environment, capture_output=True, text=True, timeout=30).stdout.strip().split(" ", 1)
        return said[0], said[1] if len(said) > 1 else ""

    def only_these(requests):
        for _, method, _, headers in requests:
            check(method == "GET" and len(headers) == len(SAID) + 1 and {k: v for k, v in headers if k != "Host"} == SAID, headers)

    # Over HTTP, which only a test may: the same words on both systems. Sent on, and no cookie comes back; neither does the next one that asks bring one.
    for _ in range(2):
        check(get(plain, "/latest", None) == (ALL, "the file") and [a[2] for a in asked] == ["/latest", "/moved", "/there"], asked)
        only_these(asked)
    check(get(plain, "/nowhere", None)[0] == NOT_THERE and get(plain, "/there", None, "7")[0] == TOO_LARGE and get(plain, "/around", None)[0] == NO_CONNECTION and len(asked) == 4, asked)
    # One that takes the request and never answers: whoever does not want it any more does not wait for it.
    with socket.create_server(("localhost", 0)) as silent:
        said = subprocess.run([PROGRAM, "fetch-stop", "http://localhost:%d/there" % silent.getsockname()[1], "20"], env=environment, capture_output=True, text=True, timeout=60)
        check(said.returncode == 0 and int(said.stdout.split()[0]) < 300, said.stdout)
    if WINDOWS:
        check(get(first, "/there", None) == (NO_CONNECTION, "") and not asked and get(unnamed, "/there", None) == (NO_CONNECTION, "") and not asked, asked)
        raise SystemExit(0)
    check(get(first, "/there") == (ALL, "the file") and len(asked) == 1, asked)
    only_these(asked)
    # Sent on twice, as GitHub does it. Nothing more is said on the way, and the cookie that came with the first answer neither.
    check(get(first, "/latest") == (ALL, "the file") and [a[2] for a in asked] == ["/latest", "/moved", "/there"], asked)
    only_these(asked)
    check(get(first, "/nowhere")[0] == NOT_THERE, asked)
    # Not to HTTP, not to a file of this machine, and not to somebody whom nobody vouches for.
    for path in ("/plain", "/file", "/other"):
        check(get(first, path) == (NO_CONNECTION, "") and len(asked) == 1, (path, asked))
    # Another one's certificate, one for another name, and one that the system does not know: not one word is said to them.
    check(get(other, "/there") == (NO_CONNECTION, "") and not asked, asked)
    check(get(unnamed, "/there", wrong_name + ".pem") == (NO_CONNECTION, "") and not asked, asked)
    check(get(first, "/there", None) == (NO_CONNECTION, "") and not asked, asked)
    check(get(other, "/there", None) == (NO_CONNECTION, "") and not asked, asked)  # (SSL_CERT_FILE of whoever starts the app would have let it in)
    check(sorted(os.listdir(home)) == [".config", ".curlrc"], os.listdir(home))
except SystemExit:
    pass
finally:
    shutil.rmtree(work, ignore_errors=True)
print("all checks passed" if not failed else "%d checks FAILED" % failed)
sys.exit(1 if failed else 0)
