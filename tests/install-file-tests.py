"""The file that a Steam Frame is given (packages/frame/installer.sh), as it is opened there: a made-up home with a made-up Steam, a server of this test's own on this machine, and a package with the
program that was built here. install-file-tests.py KYTYLINK LIBRARY [more shells]

Nothing of whoever runs it is touched: HOME, XDG_* and the programs that show windows are the test's."""
import functools
import http.server
import os
import re
import shutil
import signal
import ssl
import subprocess
import sys
import tarfile
import tempfile
import threading
import time

REPOSITORY = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROGRAM, LIBRARY = sys.argv[1:3]
SHELLS = [["sh"]] + [s.split() for s in sys.argv[3:]]
ENTRY, SCRIPT = "/install-kytylink-frame.desktop", "/frame.sh"
failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print("FAILED line %d: %s" % (sys._getframe(1).f_lineno, what), flush=True)


for needed in ("curl", "openssl", "bash", "flock"):
    if shutil.which(needed) is None:
        print("no " + needed)
        sys.exit(77)
if os.geteuid() == 0:
    print("not as root")
    sys.exit(77)

work = tempfile.mkdtemp(prefix="kytylink file ")
os.makedirs(work + "/server")
subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "2", "-subj", "/CN=localhost", "-addext", "subjectAltName=DNS:localhost", "-keyout", work + "/key.pem", "-out",
                work + "/cert.pem"], check=True, capture_output=True)


class Server(http.server.SimpleHTTPRequestHandler):
    mode = "whole"
    asked = []

    def do_GET(self):
        Server.asked.append(self.path)
        file = work + "/server" + self.path
        if Server.mode == "elsewhere":
            self.send_response(302)
            self.send_header("Location", "https://localhost:%d/x%s" % (port, self.path))
            self.end_headers()
            return
        if Server.mode == "away" or not os.path.exists(file):
            self.send_error(404)
            return
        data = open(file, "rb").read()
        if Server.mode == "other":
            data = data[:-9] + b"x" + data[-8:]
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if Server.mode == "whole" or Server.mode == "other":
            self.wfile.write(data)
        else:
            self.wfile.write(data[: len(data) // 2])
            self.wfile.flush()
            if Server.mode == "stands":
                time.sleep(4)

    def log_message(self, *ignored):
        pass


server = http.server.ThreadingHTTPServer(("localhost", 0), functools.partial(Server, directory=work + "/server"))
port = server.server_address[1]
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(work + "/cert.pem", work + "/key.pem")
server.socket = context.wrap_socket(server.socket, server_side=True)
server.handle_error = lambda *ignored: None
threading.Thread(target=server.serve_forever, daemon=True).start()

# Only these programs are there, and those that show windows write down what they were to show.
tools = work + "/tools"
os.makedirs(tools)
for tool in ("sh bash sed awk tar gzip curl sha256sum df mktemp mkdir chmod rm stat id cat flock kill readlink dirname env").split():
    os.symlink(shutil.which(tool), tools + "/" + tool)


def tool(name, text):
    if os.path.lexists(tools + "/" + name):
        os.remove(tools + "/" + name)
    with open(tools + "/" + name, "w") as f:
        f.write("#!/bin/sh\n" + text)
    os.chmod(tools + "/" + name, 0o755)


tool("uname", '[ "$1" = -m ] && echo aarch64 || echo Linux\n')
tool("kdialog", 'printf "%s\\n" "$4" >> "$HOME/windows"\ncase $4 in Downloading*) exec sleep 9 ;; esac\n')
os.symlink(shutil.which("sleep"), tools + "/sleep")


def package(version, broken=""):
    """The packed folder, with a program that says it is of that version."""
    name = "kytylink-%s-frame" % version
    folder = work + "/packages/" + name
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder + "/bin")
    os.makedirs(folder + "/lib/kytylink")
    shutil.copy(PROGRAM, folder + "/bin/kytylink")
    shutil.copy(LIBRARY, folder + "/lib/kytylink/libpyrowave-shared.so.1")
    shutil.copy(REPOSITORY + "/packages/frame/kytylink.sh", folder)
    if broken:
        with open(folder + "/bin/kytylink", "w") as f:
            f.write(broken)
    with open(folder + "/version", "w") as f:
        f.write(version)
    with tarfile.open(work + "/server/" + name + ".tar.gz", "w:gz") as tar:
        tar.add(folder, name)
    out = work + "/files-" + version
    os.makedirs(out, exist_ok=True)
    subprocess.run(["bash", REPOSITORY + "/packages/frame/installer.sh", work + "/server/" + name + ".tar.gz", "https://localhost:%d" % port, out], check=True, stdout=subprocess.DEVNULL)
    return out


def exec_of(entry):
    """The words of its Exec, as the specification of such entries has them read."""
    line = re.search(r"^Exec=(.*)$", open(entry).read(), re.M).group(1).replace("\\\\", "\\")
    words = [m.group(1) if m.group(1) is not None else m.group(2) for m in re.finditer(r'"((?:[^"\\]|\\.)*)"|([^ "]+)', line)]
    return [entry if w == "%k" else re.sub(r'\\(["`$\\])', r"\1", w) for w in words]


class Home:
    def __init__(self):
        self.path = tempfile.mkdtemp(prefix="home", dir=work)
        self.own = self.path + "/.local/share/kytylink"
        self.config = self.path + "/.local/share/Steam/userdata/10/config"
        os.makedirs(self.config)
        os.makedirs(self.path + "/run", 0o700)
        open(self.config + "/localconfig.vdf", "w").close()
        self.env = {"HOME": self.path, "PATH": tools, "XDG_RUNTIME_DIR": self.path + "/run", "CURL_CA_BUNDLE": work + "/cert.pem", "SDL_VIDEO_DRIVER": "x11", "SteamGameId": "77", "LANG": "C"}

    def start(self, words, **more):
        return subprocess.Popen(words, env=self.env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, start_new_session=True, **more)

    def open(self, file, shell=("sh",), **more):
        words = exec_of(file + ENTRY) if shell == ("desktop",) else list(shell) + [file + SCRIPT]
        if os.path.exists(self.path + "/windows"):
            os.remove(self.path + "/windows")
        return self.start(words, **more).wait(60)

    def windows(self):
        return open(self.path + "/windows").read() if os.path.exists(self.path + "/windows") else ""

    def version(self):
        try:
            return open(self.own + "/app/version").read()
        except OSError:
            return ""

    def steam(self):
        try:
            return open(self.config + "/shortcuts.vdf", "rb").read()
        except OSError:
            return b""

    def is_clean(self):
        return not [f for f in os.listdir(self.own) if f.startswith("down.") or f in ("app-new", "app-before")]


one, two = package("0.1.0"), package("0.2.0")
entry = open(one + ENTRY).read()
check(entry.startswith("#!/usr/bin/env xdg-open\n[Desktop Entry]\n") and entry.index("[Desktop Entry]") <= 32, "a desktop knows the file by its beginning")
check(all(line == "" or line.startswith("#") or re.match(r"^(\[Desktop Entry\]|[A-Za-z]+=.*)$", line) for line in entry.split("\n")), "nothing else is in the entry")
check(os.path.getsize(one + ENTRY) < 20000, "it is small")

# Opened: fresh, once more, a newer one. The window of the program cannot come here, so what it says is shown in another way.
for shell in [("desktop",)] + [tuple(s) for s in SHELLS]:
    home = Home()
    Server.mode, Server.asked = "whole", []
    os.makedirs(home.own)
    for name in ("key", "settings"):
        open(home.own + "/" + name, "w").write("kept")
    for file, version in ((one, "0.1.0"), (one, "0.1.0"), (two, "0.2.0")):
        code = home.open(file, shell)
        said = home.windows()
        check(code == 0 and home.version() == version and home.is_clean(), "%s installs %s: %d" % (shell, version, code))
        check(said.startswith("Downloading KytyLink " + version) and "Installed.\nAdded to Steam.\nStart KytyLink from Steam." in said, "it says so: " + said)
        list_ = home.steam()
        check(list_.count(b"\1AppName\0KytyLink\0") == 1 and ('"%s/app/kytylink.sh"' % home.own).encode() in list_, "one entry in Steam")
        check(open(home.own + "/key").read() == "kept" and open(home.own + "/settings").read() == "kept", "key and settings stay")
    check(Server.asked == ["/kytylink-0.1.0-frame.tar.gz"] * 2 + ["/kytylink-0.2.0-frame.tar.gz"], "three requests, one for each: %s" % Server.asked)
    check(sorted(os.listdir(home.path + "/.local/share/applications")) == ["kytylink-remove.desktop", "kytylink.desktop"], "the menu")
    check(home.start(["sh", home.own + "/app/kytylink.sh", "--help"]).wait(20) == 2, "what is in its place starts")

# A desktop's own way of reading the entry, where there is one.
if shutil.which("gio"):
    home = Home()
    home.env["DBUS_SESSION_BUS_ADDRESS"] = "disabled:"
    subprocess.run([shutil.which("gio"), "launch", one + ENTRY], env=home.env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    for _ in range(200):
        if "Start KytyLink" in home.windows():
            break
        time.sleep(0.1)
    check(home.version() == "0.1.0" and "Added to Steam" in home.windows(), "gio launch: " + home.windows())
else:
    print("no gio: that way of opening it was not tried")

# Steam has it from an older folder.
home = Home()
old = home.path + "/kytylink-0.1.0-frame/kytylink.sh"
with open(home.config + "/shortcuts.vdf", "wb") as f:
    f.write(b"\0shortcuts\0\0" b"0\0\2appid\0\5\0\0\x90\1AppName\0KytyLink\0\1Exe\0\"" + old.encode() + b"\"\0\1LaunchOptions\0mine\0\x08\x08\x08")
check(home.open(one) == 0 and home.steam().count(b"AppName") == 1 and old.encode() not in home.steam() and b"mine" in home.steam() and b"\5\0\0\x90" in home.steam(), "the old entry is mended")

# What can go wrong. The older one is there before, and has to be there afterwards.
home = Home()
check(home.open(one) == 0, "the older one")
Server.asked = []


def refused(words, **more):
    code = home.open(two, **more)
    check(code != 0 and words in home.windows(), "%d, %s: %s" % (code, words, home.windows()))
    check(home.version() == "0.1.0" and home.is_clean() and home.steam().count(b"AppName") == 1, "the older one stays")


for mode, words in (("half", "not downloaded"), ("away", "not downloaded"), ("elsewhere", "not downloaded"), ("other", "thrown away")):
    Server.mode = mode
    refused(words)
check(not [a for a in Server.asked if a.startswith("/x/")], "it goes nowhere else")
Server.mode = "whole"
good = home.env.pop("CURL_CA_BUNDLE")
refused("not downloaded")  # nobody vouches for the server
home.env["CURL_CA_BUNDLE"] = good

size = os.path.getsize(work + "/server/kytylink-0.2.0-frame.tar.gz")


def limit(kilobytes):  # a limit on how large a file may get stands for the full disk
    import resource

    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (kilobytes * 1024, kilobytes * 1024))


refused("not downloaded", preexec_fn=lambda: limit(size // 2048))
refused("not unpacked", preexec_fn=lambda: limit(size // 1024 + 64))
tool("df", "echo x; echo a b c 1000 d e\n")
refused("Not enough room")
os.remove(tools + "/df")
os.symlink(shutil.which("df"), tools + "/df")
tool("uname", '[ "$1" = -m ] && echo x86_64 || echo Linux\n')
refused("for a Steam Frame")
tool("uname", '[ "$1" = -m ] && echo aarch64 || echo Linux\n')

# Stopped in the middle, softly and hard; and opened twice.
Server.mode = "stands"
for how in (signal.SIGTERM, signal.SIGKILL):
    running = home.start(["sh", two + SCRIPT])
    time.sleep(1.5)
    check(home.open(two) != 0 and "already" in home.windows(), "a second one at the same time: " + home.windows())
    os.killpg(running.pid, how)
    running.wait(20)
    check(home.version() == "0.1.0" and (how == signal.SIGKILL or home.is_clean()), "stopped, and the older one is there")
Server.mode = "whole"
check(home.open(two) == 0 and home.version() == "0.2.0" and home.is_clean(), "and after that it goes")

# A program that does not start on this headset, and one that breaks only with a window.
file = package("0.3.0", "no program\n")
check(home.open(file) != 0 and "does not start" in home.windows() and home.version() == "0.2.0" and home.is_clean(), "one that does not start: " + home.windows())
file = package("0.4.0", '#!/bin/sh\n[ "$2" = --hidden ] || kill -SEGV $$\necho "Installed without."\nexit 3\n')
check(home.open(file) == 0 and "Installed without." in home.windows(), "one without a window: " + home.windows())

# Other programs for the windows, and none.
os.rename(tools + "/kdialog", tools + "/kdialog-away")
check(home.open(two) == 0 and home.version() == "0.2.0", "without any program for windows")
tool("zenity", 'printf "%s\\n" "${3#--text=}" >> "$HOME/windows"\n')
check(home.open(two) == 0 and "Start KytyLink from Steam." in home.windows(), "zenity: " + home.windows())
os.remove(tools + "/zenity")
os.rename(tools + "/kdialog-away", tools + "/kdialog")

# With a window that nobody sees, where a graphics card's driver can draw into one: it says so itself.
home.env["SDL_VIDEO_DRIVER"] = "offscreen"
if "VK_DRIVER_FILES" in os.environ:
    home.env["VK_DRIVER_FILES"] = os.environ["VK_DRIVER_FILES"]
code = home.start([home.own + "/app/bin/kytylink", "--install", "--seconds", "2"]).wait(60)
check(code in (0, 3), "with a window: %d" % code)
print("a window was drawn" if code == 0 else "no window can be drawn here: that was not tried")
home.env["SDL_VIDEO_DRIVER"] = "x11"

# Removed: nobody can be asked without a window, so nothing is.
check(home.start(["sh", home.own + "/app/kytylink.sh", "--remove"]).wait(20) != 0 and home.version() == "0.2.0", "it is not removed without a question")

server.shutdown()
shutil.rmtree(work, ignore_errors=True)
print("all checks passed" if failed == 0 else "%d checks FAILED" % failed)
sys.exit(1 if failed else 0)
