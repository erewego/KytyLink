"""What packages/release.sh refuses: a repository of this test's own with made-up packages, a made-up key, and a page of releases that is a folder. Nothing is built, and no network is asked for anything."""
import os
import shutil
import subprocess
import sys
import tempfile

REPOSITORY = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AT = "https://localhost/made-up/releases/download/v9.8.7"
failed = 0


def check(ok, what):
    global failed
    if not ok:
        failed += 1
        print("FAILED line %d: %s" % (sys._getframe(1).f_lineno, what), flush=True)


for needed in ("bash", "git", "tar", "sha256sum"):
    if shutil.which(needed) is None:
        print("no " + needed)
        sys.exit(77)

work = tempfile.mkdtemp(prefix="kytylink-release-")
repo, out, tools, page = (work + "/" + name for name in ("repo", "out", "tools", "page"))


def write(file, text, mode=0o644):
    os.makedirs(os.path.dirname(file), exist_ok=True)
    with open(file, "w") as f:
        f.write(text)
    os.chmod(file, mode)


def git(*words):
    subprocess.run(["git", "-c", "user.name=test", "-c", "user.email=test@localhost", *words], cwd=repo, check=True, capture_output=True)


def keys(*digits):
    write(repo + "/app/update/releaseKeys.h", "RELEASE_KEYS = {\n" + "".join('\t"%s", // a key\n' % d for d in digits) + "};\n")
    git("add", "-A")
    git("commit", "--allow-empty", "-m", "keys")


def release(*words, key=None, **more):
    env = {"PATH": tools + ":" + os.environ["PATH"], "HOME": work + "/home", "RELEASE_AT": AT, "APPIMAGE_RUNTIME": "said", "PAGE": page, **more}
    if key:
        env["KYTYLINK_RELEASE_KEY"] = key
    done = subprocess.run(["bash", repo + "/packages/release.sh", *words], env=env, capture_output=True, text=True, timeout=60)
    return done.returncode, done.stdout + done.stderr


def refuses(words, *args, **more):
    code, said = release(*args, **more)
    check(code == 1 and words in said, (code, said))


def takes(words, *args, **more):
    code, said = release(*args, **more)
    check(code == 0 and words in said, (code, said))


def published():
    """All that is in the folder is on the page, and this release is the latest one."""
    shutil.rmtree(page, ignore_errors=True)
    for where in ("download/v9.8.7", "latest/download"):
        shutil.copytree(out, page + "/made-up/releases/" + where)


try:
    for file in ("packages/release.sh", "packages/frame/installer.sh", "packages/frame/install.sh"):
        os.makedirs(os.path.dirname(repo + "/" + file), exist_ok=True)
        shutil.copy(REPOSITORY + "/" + file, repo + "/" + file)
    os.makedirs(work + "/home")
    write(repo + "/CMakeLists.txt", "project(KytyLink VERSION 9.8.7 LANGUAGES CXX)\n")
    write(repo + "/packages/sources.sh", "exit 0\n")
    write(repo + "/packages/frame/HOWTO.md", AT + "/frame.sh\n")
    for notice in ("LICENSE", "THIRD-PARTY.md", "app/ui/Roboto-LICENSE.txt"):
        write(repo + "/" + notice, "a notice\n")
    for part, folder, file in (("windows", "windows", "windows.zip"), ("linux", "linux-x86_64", "linux-x86_64.tar.gz"), ("frame", "frame", "frame.tar.gz"), ("quest", "quest", "quest.apk")):
        write(repo + "/packages/%s/build.sh" % part, """set -e
mkdir -p "$OUT/kytylink-9.8.7-{1}"; cp LICENSE THIRD-PARTY.md app/ui/Roboto-LICENSE.txt "$OUT/kytylink-9.8.7-{1}"
tar -C "$OUT" -czf "$OUT/kytylink-9.8.7-{2}" kytylink-9.8.7-{1}
[ {0} != linux ] || echo image > "$OUT/kytylink-9.8.7-linux-x86_64.AppImage"
""".format(part, folder, file))
    # CMake unpacks, and builds the program that signs: here one that only says whose key it was given.
    write(tools + "/cmake", """#!/bin/sh
case $1 in
	-E) exec tar xf "$4" ;;
	-S) mkdir -p "$4" ;;
	--build) printf '#!/bin/sh\\n[ "$1" != sign ] || cat "$2" > "$4"\\n' > "$2/release_key"; chmod +x "$2/release_key" ;;
esac
""", 0o755)
    write(tools + "/curl", """#!/bin/sh
while [ $# -gt 1 ]; do [ "$1" != -o ] || to=$2; shift; done
if [ -f "$PAGE/${1#https://localhost/}" ]; then cp "$PAGE/${1#https://localhost/}" "$to"; printf 200; else printf 404; fi
""", 0o755)
    write(work + "/safe/key", "a made-up key\n", 0o600)
    key = work + "/safe/key"
    git("init", "-q")
    keys("ab" * 32, "")

    # As it is meant to be.
    takes("quest: ", out, "windows", "linux", "frame", "quest")
    takes("kytylink-release.sig", out, "sums", key=key)
    check(open(out + "/kytylink-release.sig").read() == "a made-up key\n", "signed with that key")
    published()
    takes("the apps will find it", out, "published")
    # The apps have a key: then a release without a signature is none.
    refuses("KYTYLINK_RELEASE_KEY is not said", out, "sums")
    check(not os.path.exists(out + "/kytylink-release.sig"), "no older signature stays")
    takes("NOT SIGNED", "--trial", out, "sums")
    published()
    refuses("it is not signed", out, "published")
    # The key lies where it could be published or committed, by whatever name that is said.
    os.symlink(repo, work + "/elsewhere")
    os.symlink(key, out + "/link")
    write(out + "/commits/deep/key", "a made-up key\n")
    write(repo + "/key", "a made-up key\n")
    os.symlink(repo + "/key", work + "/safe/link")
    for place, words in ((repo + "/key", "in the checkout"), (work + "/elsewhere/key", "in the checkout"), (work + "/safe/link", "in the checkout"), (out + "/commits/deep/key", "in the folder"), (out + "/link", "in the folder")):
        refuses(words, out, "sums", key=place)
        refuses(words, "--trial", out, "quest", key=place)  # (not only when it is used)
    refuses("there is no key file", out, "sums", key=work + "/nowhere")
    os.remove(repo + "/key")
    os.remove(out + "/link")
    shutil.rmtree(out + "/commits/deep")
    # A package that is not the one that was made, though it says it is of this commit.
    for name in ("kytylink-9.8.7-windows.zip", "kytylink-9.8.7-linux-x86_64.AppImage", "frame.sh"):
        whole = open(out + "/" + name, "rb").read()
        with open(out + "/" + name, "ab") as f:
            f.write(b"x")
        refuses(name + " is not the one that was made", out, "sums", key=key)
        with open(out + "/" + name, "wb") as f:
            f.write(whole)
    takes("kytylink-release.sig", out, "sums", key=key)
    # As long as the apps have no key nothing has to be signed.
    keys("", "")
    refuses("is from", out, "sums")
    takes("quest: ", out, "windows", "linux", "frame", "quest")
    takes("NOT SIGNED", out, "sums")
    published()
    takes("not signed: no app offers it", out, "published")
finally:
    shutil.rmtree(work, ignore_errors=True)
print("all checks passed" if not failed else "%d checks FAILED" % failed)
sys.exit(1 if failed else 0)
