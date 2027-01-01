"""The file that a Steam Frame is given (packages/frame/installer.sh), as it is opened there: a made-up home with a made-up Steam, a server of this test's own on this machine, and a package with the
program that was built here. install-file-tests.py KYTYLINK LIBRARY [PART/PARTS] [more shells]

Nothing of whoever runs it is touched: HOME, XDG_* and the programs that show windows are the test's."""
import fcntl
import functools
import http.server
import os
import pty
import re
import shutil
import signal
import ssl
import subprocess
import sys
import tarfile
import tempfile
import termios
import threading
import time

REPOSITORY = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PROGRAM, LIBRARY = sys.argv[1:3]
WORDS = sys.argv[3:]
# The program writes down which version it is, so the older package here has to be of that one. The newer one is made up.
OURS = re.search(r"project\(KytyLink VERSION ([0-9.]+)", open(REPOSITORY + "/CMakeLists.txt").read()).group(1)
PART, PARTS = [int(n) for n in WORDS.pop(0).split("/")] if WORDS and re.fullmatch(r"\d+/\d+", WORDS[0]) else (1, 1)
SHELLS = [["sh"]] + [s.split() for s in WORDS]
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
        mode = Server.mode
        file = work + "/server" + self.path
        if mode in ("moved", "elsewhere", "around", "plain") and (mode == "around" or not self.path.startswith("/x/")):
            self.send_response(302)
            self.send_header("Location", "%s://localhost:%d/x%s" % ("http" if mode == "plain" else "https", port, self.path))
            self.end_headers()
            return
        if mode in ("moved", "elsewhere"):  # there it lies, or another file
            mode = "whole" if mode == "moved" else "other"
            file = work + "/server" + self.path[2:]
        if mode == "away" or not os.path.exists(file):
            self.send_error(404)
            return
        data = open(file, "rb").read()
        if mode == "other":
            data = data[:-9] + b"x" + data[-8:]
        if mode == "more":
            data += bytes(1 << 20)
        self.send_response(200)
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        if mode in ("whole", "other", "more"):
            self.wfile.write(data)
        else:
            self.wfile.write(data[: len(data) // 2])
            self.wfile.flush()
            if mode == "stands":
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
for tool in ("sh bash sed awk tar gzip curl sha256sum df mktemp mkdir chmod rm stat id cat flock kill readlink dirname env head grep rmdir").split():
    os.symlink(shutil.which(tool), tools + "/" + tool)


def tool(name, text):
    if os.path.lexists(tools + "/" + name):
        os.remove(tools + "/" + name)
    with open(tools + "/" + name, "w") as f:
        f.write("#!/bin/sh\n" + text)
    os.chmod(tools + "/" + name, 0o755)


tool("uname", '[ "$1" = -m ] && echo aarch64 || echo Linux\n')
# A question goes into "questions", with its buttons, and is answered with what is in "answer" (0 if nothing is), as kdialog does it: 1 is its "no", 2 a window that was closed. With "stop" there
# the window beside the download is closed after a second, with that result.
KDIALOG = """case $1 in --help) %s exit ;; esac
case $3 in
	--yesno) printf "%%s\\n" "$4" "[$6] [$8]" >> "$HOME/questions"; [ ! -f "$HOME/answer" ] || exit "$(cat "$HOME/answer")"; exit 0 ;;
	--passivepopup) echo popup >> "$HOME/questions"; exit 0 ;;
esac
printf "%%s\\n" "$4" >> "$HOME/windows"
case $4 in Downloading*) [ "$5 $6" = "--ok-label Cancel" ] || echo "no Cancel" >> "$HOME/windows"; [ ! -f "$HOME/stop" ] || { sleep 1; exit "$(cat "$HOME/stop")"; }; exec sleep 9 ;; esac
"""
tool("kdialog", KDIALOG % 'echo "  --ok-label <text>";')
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
    with open(folder + "/number", "w") as f:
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
    def __init__(self, name="home"):
        self.path = tempfile.mkdtemp(prefix=name, dir=work)
        self.own = self.path + "/.local/share/kytylink"
        self.config = self.path + "/.local/share/Steam/userdata/10/config"
        os.makedirs(self.config)
        os.makedirs(self.path + "/run", 0o700)
        open(self.config + "/localconfig.vdf", "w").close()
        self.env = {"HOME": self.path, "PATH": tools, "XDG_RUNTIME_DIR": self.path + "/run", "CURL_CA_BUNDLE": work + "/cert.pem", "SDL_VIDEO_DRIVER": "x11", "DISPLAY": ":7777", "SteamGameId": "77", "LANG": "C"}
        with open(self.path + "/.wgetrc", "w") as f:
            f.write("ca_certificate = %s/cert.pem\n" % work)

    def start(self, words, **more):
        return subprocess.Popen(words, env=self.env, **{"stdin": subprocess.DEVNULL, "stdout": subprocess.DEVNULL, "stderr": subprocess.DEVNULL, "start_new_session": True, **more})

    def open(self, file, shell=("sh",), words=(), **more):
        words = (exec_of(file + ENTRY) if shell == ("desktop",) else list(shell) + [file + SCRIPT]) + list(words)
        for name in ("windows", "questions"):
            if os.path.exists(self.path + "/" + name):
                os.remove(self.path + "/" + name)
        return self.start(words, **more).wait(60)

    def windows(self, name="windows"):
        return open(self.path + "/" + name).read() if os.path.exists(self.path + "/" + name) else ""

    def set(self, name, text):  # "answer" and "stop"
        with open(self.path + "/" + name, "w") as f:
            f.write(text)

    def all(self):
        """Everything that is there but what the test writes itself: names, contents, and when it was changed."""
        found = {}
        for folder, folders, files in os.walk(self.path):
            for name in folders + files:
                path = folder + "/" + name
                if folder != self.path or name not in ("windows", "questions", "answer", "stop"):
                    found[path] = (os.lstat(path).st_mtime_ns, open(path, "rb").read() if name in files and os.path.isfile(path) else b"")
        return found

    def version(self):
        try:
            return open(self.own + "/app/number").read()
        except OSError:
            return ""

    def says(self, version):  # (the program writes down its own version, which is the same in all packages here)
        with open(self.own + "/app/version", "w") as f:
            f.write(version + "\n")

    def steam(self):
        try:
            return open(self.config + "/shortcuts.vdf", "rb").read()
        except OSError:
            return b""

    def is_clean(self):
        return not [f for f in os.listdir(self.own) if f.startswith("down.") or f in ("app-new", "app-before")]


one, two = package(OURS), package("0.2.0")
GOES = "It goes into your home folder and into Steam.\n"


def the_entry():
    entry = open(one + ENTRY).read()
    check(entry.startswith("#!/usr/bin/env xdg-open\n[Desktop Entry]\n"), "a desktop entry")
    check("\nName=Install KytyLink " + OURS + "\n" in entry, "it says which version")
    check(all(line == "" or line.startswith("#") or re.match(r"^(\[Desktop Entry\]|[A-Za-z]+=.*)$", line) for line in entry.split("\n")), "nothing else is in the entry")
    check("".join(line[2:] + "\n" for line in entry.split("\n") if line.startswith("#:")) == open(one + SCRIPT).read(), "the script is in it")
    check(os.path.getsize(one + ENTRY) < 20000, "it is small")


def opened():
    """Fresh, once more, a newer one. The window of the program cannot come here, so what it says is shown in another way."""
    for shell in [("desktop",)] + [tuple(s) for s in SHELLS]:
        home = Home()
        Server.mode, Server.asked = "whole", []
        os.makedirs(home.own)
        for name in ("key", "settings"):
            open(home.own + "/" + name, "w").write("kept")
        for file, version, question in ((one, OURS, "Install KytyLink " + OURS + "?\n" + GOES + "[Install] [Cancel]\n"), (one, OURS, "Install again?\nKytyLink " + OURS + " is installed.\n" + GOES + "[Install] [Cancel]\n"),
                                        (two, "0.2.0", "Update KytyLink?\n" + OURS + " is installed, this is 0.2.0.\n" + GOES + "[Update] [Cancel]\n")):
            code = home.open(file, shell)
            said = home.windows()
            check(home.windows("questions") == question, "it asks once: " + home.windows("questions"))
            check(code == 0 and home.version() == version and home.is_clean(), "%s installs %s: %d" % (shell, version, code))
            check(said == "Downloading %s\nInstalled.\nIn Steam.\nStart KytyLink from Steam.\n" % version, "it says so: " + said)
            list_ = home.steam()
            check(list_.count(b"\1AppName\0KytyLink\0") == 1 and ('"%s/app/kytylink.sh"' % home.own).encode() in list_, "one entry in Steam")
            check(open(home.own + "/key").read() == "kept" and open(home.own + "/settings").read() == "kept", "key and settings stay")
        check(Server.asked == ["/kytylink-" + OURS + "-frame.tar.gz"] * 2 + ["/kytylink-0.2.0-frame.tar.gz"], "three requests, one for each: %s" % Server.asked)
        check(sorted(os.listdir(home.path + "/.local/share/applications")) == ["kytylink-remove.desktop", "kytylink.desktop"], "the menu")
        check(home.start(["sh", home.own + "/app/kytylink.sh", "--help"]).wait(20) == 2, "what is in its place starts")


def asked():
    """No, and a window that was closed: nothing has changed, nothing was fetched and nothing more is said."""
    for older in (False, True):
        home = with_an_older_one() if older else Home()
        Server.asked = []
        before = home.all()
        for answer in ("1", "2"):
            home.set("answer", answer)
            code = home.open(two)
            check(code == 0 and home.windows() == "" and home.windows("questions").count("[Cancel]") == 1, "%s: %d %s" % (answer, code, home.windows()))
            check(home.all() == before and Server.asked == [] and os.path.exists(home.own) == older, "nothing has changed")
    # One that does not say which it is, as the very first ones.
    os.remove(home.own + "/app/version")
    home.open(two)
    check(home.windows("questions") == "Update KytyLink?\nAn older one is installed, this is 0.2.0.\n" + GOES + "[Update] [Cancel]\n", "of the first ones: " + home.windows("questions"))
    # A newer one: one question, with both.
    check(home.open(two, words=["--yes"]) == 0 and home.version() == "0.2.0" and home.windows("questions") == "", "without a question: " + home.windows())
    home.says("0.2.0")
    before = home.all()
    check(home.open(one) == 0 and home.all() == before and home.windows("questions") == "0.2.0 is installed.\nThis file has the older " + OURS + ".\n" + GOES + "[Install older] [Cancel]\n", home.windows("questions"))
    home.set("answer", "0")
    check(home.open(one) == 0 and home.version() == OURS and home.windows("questions").count("[Cancel]") == 1 and "In Steam." in home.windows(), "the older one: " + home.windows())


def nobody_to_ask():
    """Over SSH: no screen and no terminal."""
    home = Home()
    del home.env["DISPLAY"]
    Server.mode, Server.asked = "whole", []
    before = home.all()
    for words, good in (([], False), (["--what"], False), (["--yes"], True)):
        running = home.start(["sh", one + SCRIPT] + words, stdout=subprocess.PIPE, text=True)
        said = running.communicate(timeout=60)[0]
        check((running.returncode == 0) == good and (home.version() == OURS) == good, "%s: %d %s" % (words, running.returncode, said))
        if not good:
            check(home.all() == before and Server.asked == [], "and nothing has changed")
        if not words:
            check(said == "Not installed.\nNobody can be asked here. With --yes it installs without asking.\n", said)
    check(home.windows("questions") == "", "no window has asked")
    # So the programs for windows end there: kdialog breaks off, and zenity says 1, which is its "no" elsewhere.
    os.rename(tools + "/kdialog", tools + "/kdialog-away")
    for name, text in (("zenity", "exit 1\n"), ("kdialog", "exit 134\n")):
        tool(name, text)
        home = with_an_older_one()
        del home.env["DISPLAY"]
        running = home.start(["sh", two + SCRIPT, "--yes"], stdout=subprocess.PIPE, text=True)
        said = running.communicate(timeout=60)[0]
        check(running.returncode == 0 and home.version() == "0.2.0" and said.startswith("Downloading 0.2.0\nInstalled.\n"), "with %s: %d %s" % (name, running.returncode, said))
        Server.mode = "stands"
        running = home.start(["sh", two + SCRIPT, "--yes"], stdout=subprocess.PIPE, text=True)
        said = running.communicate(timeout=60)[0]
        check(running.returncode != 0 and "Not downloaded" in said, "and what goes wrong is no success: %d %s" % (running.returncode, said))
        Server.mode = "whole"
    os.remove(tools + "/zenity")
    os.rename(tools + "/kdialog-away", tools + "/kdialog")


def cancelled():
    """While it downloads: by the button and by closing the window, fresh and with an older one."""
    for result in ("0", "2"):
        for older in (False, True):
            home = with_an_older_one() if older else Home()
            steam = home.steam()
            home.set("stop", result)
            Server.mode = "stands"
            begin = time.monotonic()
            code = home.open(two)
            took = time.monotonic() - begin
            check(code == 0 and home.windows() == "Downloading 0.2.0\n" and took < 3.5, "%s: %d in %.1f s, %s" % (result, code, took, home.windows()))
            left = [p for p in os.listdir("/proc") if p.isdigit() and b"localhost:%d/kytylink-0.2.0" % port in read_of("/proc/%s/cmdline" % p)]
            check(left == [], "nobody downloads any more: %s" % left)
            check(home.version() == (OURS if older else "") and home.steam() == steam and (home.is_clean() if older else not os.path.exists(home.own)), "nothing is left of it")
            Server.mode = "whole"
            os.remove(home.path + "/stop")
            check(home.open(two) == 0 and home.version() == "0.2.0", "and after that it goes")
    # A window that did not come stops nothing.
    home = with_an_older_one()
    home.set("stop", "134")
    Server.mode = "stands"
    refused(home, "headset's internet")
    Server.mode = "whole"


def read_of(file):
    try:
        return open(file, "rb").read()
    except OSError:
        return b""


def by_gio():
    """A desktop's own way of reading the entries, where there is one; also with signs in the path that mean something there."""
    if not shutil.which("gio"):
        print("no gio: that way of opening it was not tried")
        return
    home = Home("ho$me`1 ")  # (no %: GLib looks for the program before it reads the %% that the specification wants)
    home.env["DBUS_SESSION_BUS_ADDRESS"] = "disabled:"
    subprocess.run([shutil.which("gio"), "launch", one + ENTRY], env=home.env, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    for _ in range(200):
        if "Start KytyLink" in home.windows():
            break
        time.sleep(0.1)
    check(home.version() == OURS and "In Steam" in home.windows(), "gio launch: " + home.windows())
    said = home.path + "/said"
    with open(said, "w") as f:
        subprocess.run([shutil.which("gio"), "launch", home.path + "/.local/share/applications/kytylink-remove.desktop"], env=home.env, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.DEVNULL, timeout=60)
    for _ in range(100):
        if os.path.getsize(said):
            break
        time.sleep(0.1)
    check(open(said).read().startswith("Not removed.\n"), "the menu's entry starts it: " + open(said).read())


def an_older_entry():
    """Steam has it from an older folder."""
    home = Home()
    old = home.path + "/kytylink-" + OURS + "-frame/kytylink.sh"
    with open(home.config + "/shortcuts.vdf", "wb") as f:
        f.write(b"\0shortcuts\0\0" b"0\0\2appid\0\5\0\0\x90\1AppName\0PS5\0\1Exe\0\"" + old.encode() + b"\"\0\1LaunchOptions\0mine\0\x08\x08\x08")
    check(home.open(one) == 0 and home.steam().count(b"AppName") == 1 and old.encode() not in home.steam() and b"mine" in home.steam() and b"\5\0\0\x90" in home.steam(), "the old entry is mended")
    check(b"\1AppName\0PS5\0" in home.steam(), "and keeps its name")


def limit(kilobytes):  # a limit on how large a file may get stands for the full disk
    import resource

    signal.signal(signal.SIGXFSZ, signal.SIG_IGN)
    resource.setrlimit(resource.RLIMIT_FSIZE, (kilobytes * 1024, kilobytes * 1024))


def with_an_older_one():
    home = Home()
    Server.mode = "whole"
    check(home.open(one) == 0, "the older one")
    Server.asked = []
    return home


def refused(home, words, **more):
    """It says so, and the older one is there as before."""
    code = home.open(two, **more)
    check(code != 0 and words in home.windows(), "%d, %s: %s" % (code, words, home.windows()))
    check(home.version() == OURS and home.is_clean() and home.steam().count(b"AppName") == 1, "the older one stays")


def bad_answers(home, more):
    for mode, words in (("half", "headset's internet"), ("away", "headset's internet"), ("elsewhere", "Wrong file"), ("around", "has moved it"), ("plain", "has moved it"), ("other", "Wrong file"), ("more", more)):
        Server.mode = mode
        refused(home, words)
    check(max(a.count("/x") for a in Server.asked) == 3, "it lets itself be sent on three times: %s" % Server.asked)
    Server.mode = "whole"


def what_can_go_wrong():
    home = with_an_older_one()
    bad_answers(home, "headset's internet")
    log = open(home.own + "/install.txt").read()
    check("the server's answer: 200x" in log, "the log says more: " + log)
    good = home.env.pop("CURL_CA_BUNDLE")
    refused(home, "certificate")  # nobody vouches for the server
    home.env["CURL_CA_BUNDLE"] = good
    size = os.path.getsize(work + "/server/kytylink-0.2.0-frame.tar.gz")
    refused(home, "Not downloaded", preexec_fn=lambda: limit(size // 2048))
    refused(home, "Not unpacked", preexec_fn=lambda: limit(size // 1024 + 64))
    tool("df", "echo x; echo a b c 1000 d e\n")
    refused(home, "No room")
    os.remove(tools + "/df")
    os.symlink(shutil.which("df"), tools + "/df")
    tool("uname", '[ "$1" = -m ] && echo x86_64 || echo Linux\n')
    refused(home, "only for a Steam Frame")
    tool("uname", '[ "$1" = -m ] && echo aarch64 || echo Linux\n')


def it_updates_itself():
    """What the app does for that: with the real program, and with a Steam that could be asked."""
    home = with_an_older_one()
    home.says("0.0.9")
    steam = home.path + "/.local/share/Steam"
    os.remove(home.config + "/shortcuts.vdf")  # (an install with Steam would ask for it)
    of_steam = lambda: {k: v for k, v in home.all().items() if k.startswith((steam, home.path + "/run"))}
    with tarfile.open(work + "/server/kytylink-0.2.0-frame.tar.gz") as tar:
        tar.extractall(home.own + "/down.x")
    program = home.own + "/down.x/kytylink-0.2.0-frame/bin/kytylink"
    # It is asked first whether it starts at all, which changes nothing and needs nothing.
    before = home.all()
    asked = subprocess.run([program, "--self-check"], env={"HOME": home.path}, capture_output=True, text=True, timeout=20)
    check((asked.returncode, asked.stdout, asked.stderr) == (0, "KytyLink " + OURS + "\n", "") and home.all() == before, asked)
    before = of_steam()
    done = subprocess.run([program, "--install", "--yes", "--files", "--hidden"], env=home.env, capture_output=True, text=True, timeout=20)
    check(done.returncode == 3 and done.stdout == "Installed.\nStart KytyLink again.\n" and home.version() == "0.2.0", done)
    check(of_steam() == before, "nothing of Steam's has changed")
    check(sorted(os.listdir(home.path + "/.local/share/applications")) == ["kytylink-remove.desktop", "kytylink.desktop"], "the menu's entries")


def sent_on():
    """The page of releases has its files somewhere else, as GitHub does."""
    home = with_an_older_one()
    Server.mode = "moved"
    Server.asked.clear()
    check(home.open(two) == 0 and home.version() == "0.2.0" and home.is_clean(), "sent on: " + home.windows())
    check(len(Server.asked) == 2 and Server.asked[1] == "/x" + Server.asked[0], "it goes there: %s" % Server.asked)
    Server.mode = "whole"


def by_wget():
    """Without curl."""
    if not shutil.which("wget"):
        print("no wget: that way was not tried")
        return
    os.remove(tools + "/curl")
    os.symlink(shutil.which("wget"), tools + "/wget")
    home = with_an_older_one()
    bad_answers(home, "Wrong file")
    os.rename(home.path + "/.wgetrc", home.path + "/away")
    refused(home, "certificate")
    os.rename(home.path + "/away", home.path + "/.wgetrc")
    Server.mode = "moved"
    check(home.open(two) == 0 and home.version() == "0.2.0" and home.is_clean(), "by wget: " + home.windows())
    Server.mode = "whole"
    os.remove(tools + "/wget")
    check(home.open(two) != 0 and "neither curl nor wget" in home.windows(), "without both")
    os.symlink(shutil.which("curl"), tools + "/curl")


def stopped():
    """In the middle, softly and hard; and opened twice."""
    home = with_an_older_one()
    Server.mode = "stands"
    for how in (signal.SIGTERM, signal.SIGKILL):
        running = home.start(["sh", two + SCRIPT])
        time.sleep(1.5)
        with open(home.own + "/install.txt", "a") as f:
            f.write("of the first\n")
        check(home.open(two) != 0 and "Still installing" in home.windows(), "a second one at the same time: " + home.windows())
        check("of the first" in open(home.own + "/install.txt").read(), "and it leaves the first one's log")
        os.killpg(running.pid, how)
        running.wait(20)
        check(home.version() == OURS and (how == signal.SIGKILL or home.is_clean()), "stopped, and the older one is there")
    Server.mode = "whole"
    check(home.open(two) == 0 and home.version() == "0.2.0" and home.is_clean(), "and after that it goes")


def without_flock():
    os.remove(tools + "/flock")
    home = with_an_older_one()
    os.makedirs(home.own + "/down.x1")
    os.makedirs(home.own + "/down.99999999.abc")  # there is no such process
    Server.mode = "stands"
    running = home.start(["sh", two + SCRIPT])
    time.sleep(1.5)
    Server.mode = "whole"
    check(home.open(two) == 0 and home.version() == "0.2.0", "a second one at the same time: " + home.windows())
    check([f.split(".")[1] for f in os.listdir(home.own) if f.startswith("down.")] == [str(running.pid)], "it leaves the first one's folder, and only that: %s" % os.listdir(home.own))
    check(running.wait(20) != 0 and home.is_clean() and home.version() == "0.2.0", "and the first one ends")
    os.symlink(shutil.which("flock"), tools + "/flock")


def in_a_terminal():
    home = Home()
    Server.mode, Server.asked = "whole", []

    def typed(file, answer, words=()):
        ours, its = pty.openpty()
        quiet = termios.tcgetattr(its)
        quiet[3] &= ~termios.ECHO
        termios.tcsetattr(its, termios.TCSANOW, quiet)
        os.write(ours, answer)
        code = home.start(["sh", file + SCRIPT] + list(words), stdout=its, preexec_fn=lambda: fcntl.ioctl(1, termios.TIOCSCTTY, 0)).wait(60)
        os.close(its)
        said = b""
        try:
            while piece := os.read(ours, 4096):
                said += piece
        except OSError:  # (so ends a terminal that nobody has any more)
            pass
        os.close(ours)
        return code, said.decode().replace("\r\n", "\n")

    before = home.all()
    question = "Install KytyLink " + OURS + "?\n" + GOES + "Install? [y/N] "
    for answer in (b"\n", b"n\n", b"what\n", b"\4"):  # (the last one is the end of what is typed)
        code, said = typed(one, answer)
        check(code == 0 and said == question and home.all() == before and Server.asked == [], "%s: %d %s" % (answer, code, said))
    done = "Downloading " + OURS + "\nInstalled.\nIn Steam.\nStart KytyLink from Steam.\n"
    code, said = typed(one, b"y\n")
    check(code == 0 and said == question + done and home.windows() == "" and home.windows("questions") == "", "in a terminal: " + said)
    code, said = typed(one, b"", ["--yes"])
    check(code == 0 and said == done, "without a question there: " + said)
    Server.mode = "away"
    code, said = typed(two, b"yes\n")
    check(OURS + " is installed, this is 0.2.0.\n" in said and "Update? [y/N] " in said, "it names both: " + said)
    check(code != 0 and said.endswith("then do it again.\n") and home.windows() == "" and home.version() == OURS, "and what goes wrong there: " + said)
    Server.mode = "whole"


def a_newer_one_is_there():
    home = with_an_older_one()
    with open(home.own + "/app/version", "w") as f:
        f.write("9.0.0\n")
    code = home.open(one, words=["--yes"])
    check(code != 0 and home.version() == OURS and "9.0.0 installed.\nThis file has the older " + OURS + ". To have that one, remove KytyLink first." in home.windows(), "%d, %s" % (code, home.windows()))
    check(open(home.own + "/app/version").read() == "9.0.0\n" and home.is_clean(), "the newer one stays")


def programs_that_break():
    """One that does not start on this headset, and one that breaks only with a window."""
    home = with_an_older_one()
    file = package("0.3.0", "no program\n")
    check(home.open(file) != 0 and "Does not start" in home.windows() and home.version() == OURS and home.is_clean(), "one that does not start: " + home.windows())
    file = package("0.4.0", '#!/bin/sh\n[ "$2" = --hidden ] || kill -SEGV $$\necho "Installed without."\nexit 3\n')
    check(home.open(file) == 0 and "Installed without." in home.windows(), "one without a window: " + home.windows())


def other_windows():
    """Other programs for the windows, and none."""
    home = with_an_older_one()
    os.rename(tools + "/kdialog", tools + "/kdialog-away")
    # Then the program's own window asks, and here none can come.
    running = home.start(["sh", two + SCRIPT], stdout=subprocess.PIPE, text=True)
    said = running.communicate(timeout=60)[0]
    check(running.returncode != 0 and home.version() == OURS and home.is_clean() and "Nobody can be asked here." in said, "without any program for windows: " + said)
    check(home.open(two, words=["--yes"]) == 0 and home.version() == "0.2.0", "and without a question")
    tool("zenity", """if [ "$1" = --question ]; then printf "%s\\n" "${3#--text=}" "[${4#--ok-label=}] [${5#--cancel-label=}]" >> "$HOME/questions"; [ ! -f "$HOME/answer" ] || exit "$(cat "$HOME/answer")"; exit 0; fi
printf "%s\\n" "${3#--text=}" >> "$HOME/windows"
case $3 in *Downloading*) [ "$4" = --ok-label=Cancel ] || echo "no Cancel" >> "$HOME/windows"; exec sleep 9 ;; esac
""")
    check(home.open(two) == 0 and home.windows() == "Downloading 0.2.0\nInstalled.\nIn Steam.\nStart KytyLink from Steam.\n", "zenity: " + home.windows())
    check(home.windows("questions") == "Update KytyLink?\n" + OURS + " is installed, this is 0.2.0.\n" + GOES + "[Update] [Cancel]\n", "zenity asks: " + home.windows("questions"))
    before = home.all()
    home.set("answer", "1")
    check(home.open(two) == 0 and home.windows() == "" and home.all() == before, "and no is no")
    os.remove(home.path + "/answer")
    os.remove(tools + "/zenity")
    # A kdialog that cannot name its button: there is no window that says OK and does nothing.
    tool("kdialog", KDIALOG % "")
    check(home.open(two) == 0 and home.windows("questions").endswith("popup\n") and "Downloading" not in home.windows(), "an older kdialog: " + home.windows("questions"))
    os.remove(tools + "/kdialog")
    os.rename(tools + "/kdialog-away", tools + "/kdialog")


def its_own_window():
    """One that nobody sees, where a graphics card's driver can draw into it."""
    home = with_an_older_one()
    # Removed: nobody can be asked without a window, so nothing is.
    check(home.start(["sh", home.own + "/app/kytylink.sh", "--remove"]).wait(20) != 0 and home.version() == OURS, "it is not removed without a question")
    home.env["SDL_VIDEO_DRIVER"] = "offscreen"
    if "VK_DRIVER_FILES" in os.environ:
        home.env["VK_DRIVER_FILES"] = os.environ["VK_DRIVER_FILES"]
    install = [home.own + "/app/bin/kytylink", "--install", "--yes"]
    code = home.start(install + ["--seconds", "2"]).wait(60)
    check(code in (0, 3), "with a window: %d" % code)
    if code != 0:
        print("no window can be drawn here: that was not tried")
        return
    print("a window was drawn")

    def closed(before):  # what it says and its result when its window is closed, after `before`
        running = home.start(install, stdout=subprocess.PIPE, text=True)
        time.sleep(3)
        running.send_signal(signal.SIGTERM)  # (SDL makes that of it)
        time.sleep(0.5)
        before()
        said = running.communicate(timeout=60)[0]
        return running.returncode, said

    # Closed before the end, while it waits for Steam: it goes on, and says that nobody has seen the end.
    tool("steam", "sleep 60\n:\n")
    steam = home.start([tools + "/steam"])
    os.remove(home.config + "/shortcuts.vdf")
    code, said = closed(lambda: (os.killpg(steam.pid, signal.SIGKILL), steam.wait()))
    check(code == 3 and said.endswith("In Steam.\nStart KytyLink from Steam.\n"), "closed before the end: %d, %s" % (code, said))
    os.remove(tools + "/steam")
    # Closed at a question: that is no.
    os.rename(home.own + "/app", home.own + "/app-away")
    shutil.copytree(home.own + "/app-away", home.own + "/app")
    with open(home.own + "/app/version", "w") as f:
        f.write("9.0.0\n")
    install[0] = home.own + "/app-away/bin/kytylink"
    code, said = closed(lambda: None)
    check(code == 5 and said == "Cancelled.\n" and open(home.own + "/app/version").read() == "9.0.0\n", "closed at the question: %d, %s" % (code, said))
    # Started by hand it asks, whatever is there.
    before = home.all()
    install.pop()
    code, said = closed(lambda: None)
    check(code == 5 and said == "Cancelled.\n" and home.all() == before, "closed at the first question: %d, %s" % (code, said))

    # The install file, where no program for windows is: the program's own page asks.
    Server.mode = "whole"
    os.rename(tools + "/kdialog", tools + "/kdialog-away")
    fresh = Home()
    fresh.env.update({"SDL_VIDEO_DRIVER": "offscreen", **{k: v for k, v in home.env.items() if k == "VK_DRIVER_FILES"}})
    before = fresh.all()
    running = fresh.start(["sh", one + SCRIPT], stdout=subprocess.PIPE, text=True)
    page = []
    for _ in range(200):
        page = [int(p) for p in os.listdir("/proc") if p.isdigit() and read_of("/proc/%s/cmdline" % p).startswith((fresh.own + "/down.").encode())]
        if page:
            break
        time.sleep(0.05)
    time.sleep(3)
    check(page and fresh.version() == "" and not os.path.exists(fresh.path + "/.local/share/applications"), "it waits for the answer")
    for p in page:
        os.kill(p, signal.SIGTERM)
    said = running.communicate(timeout=60)[0]
    check(running.returncode == 0 and said == "Downloading " + OURS + "\n" and not os.path.exists(fresh.own) and {p for p in fresh.all() if "/.cache" not in p} == set(before), "closed there: %d, %s" % (running.returncode, said))
    os.rename(tools + "/kdialog-away", tools + "/kdialog")


def the_headset_s_layer():
    """gamescope's layer for Vulkan, which a Steam Frame switches on for all that is started: a stand-in, whose library is not there, so that Vulkan's loader says when it wants it."""
    home = with_an_older_one()
    folder = home.path + "/.local/share/vulkan/implicit_layer.d"
    os.makedirs(folder)
    with open(folder + "/standin.json", "w") as f:
        f.write("""{"file_format_version": "1.0.0", "layer": {"name": "VK_LAYER_KYTYLINK_standin", "type": "GLOBAL", "api_version": "1.3.221", "library_path": "%s/standin.so",
            "implementation_version": "1", "description": "x", "enable_environment": {"ENABLE_GAMESCOPE_WSI": "1"}, "disable_environment": {"DISABLE_GAMESCOPE_WSI": "1"}}}""" % folder)
    home.env.update({"SDL_VIDEO_DRIVER": "offscreen", "ENABLE_GAMESCOPE_WSI": "1", "VK_LOADER_DEBUG": "error,warn"})
    if "VK_DRIVER_FILES" in os.environ:
        home.env["VK_DRIVER_FILES"] = os.environ["VK_DRIVER_FILES"]

    def wanted(words, **env):
        before = dict(home.env)
        home.env.update(env)
        said = home.path + "/loader"
        with open(said, "w") as f:
            home.start(words, stderr=f, stdout=f).wait(60)
        home.env = before
        return "standin.so" in open(said).read()

    app = home.own + "/app/kytylink.sh"
    if not wanted(["sh", app, "--hidden", "--seconds", "1"]):
        print("Vulkan's loader wants no layer here: that was not tried")
        return
    check(not wanted([home.own + "/app/bin/kytylink", "--install", "--seconds", "1"]), "the installer's window has it")
    check(not wanted(["sh", app, "--hidden", "--seconds", "1"], KDE_FULL_SESSION="true"), "the app in the desktop has it")


ALL = [the_entry, opened, what_can_go_wrong, sent_on, by_gio, stopped, an_older_entry, its_own_window, without_flock, in_a_terminal, a_newer_one_is_there, programs_that_break, other_windows, by_wget, the_headset_s_layer,
       asked, nobody_to_ask, cancelled, it_updates_itself]
for test in ALL[PART - 1 :: PARTS]:
    begin = time.monotonic()
    test()
    print("%s: %.1f s" % (test.__name__, time.monotonic() - begin), flush=True)

server.shutdown()
shutil.rmtree(work, ignore_errors=True)
print("all checks passed" if failed == 0 else "%d checks FAILED" % failed)
sys.exit(1 if failed else 0)
