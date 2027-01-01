"""packages/quest/java/kytylink/app/Fetch.java on this machine's own Java, which is not Android's: a request that is not wanted any more lets go of its connection. fetch-java-tests.py"""
import os
import shutil
import subprocess
import sys
import tempfile

JAVA = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "packages", "quest", "java", "kytylink", "app", "Fetch.java")
# Somebody takes the connection and never says a word. Without end() it would wait for that as long as a read may take, half a minute.
TEST = """package kytylink.app;
final class FetchTest {
	public static void main(String[] args) throws Exception {
		try (java.net.ServerSocket silent = new java.net.ServerSocket(0, 5, java.net.InetAddress.getLoopbackAddress())) {
			Fetch fetch = Fetch.begin("https://127.0.0.1:" + silent.getLocalPort() + "/file", 100);
			java.net.Socket here = silent.accept();
			here.setSoTimeout(2000);
			while (here.getInputStream().read() < 0) { } // (its first word: it is connected)
			Thread.sleep(100);
			if (fetch.state() != Fetch.WORKS) { throw new Exception("it does not wait"); }
			fetch.end();
			long end = System.nanoTime() + 2000000000L;
			while (fetch.state() == Fetch.WORKS && System.nanoTime() < end) { Thread.sleep(5); }
			System.out.println(fetch.state() == Fetch.NO_CONNECTION ? "ended" : "it still waits: " + fetch.state());
			Fetch.begin("https://127.0.0.1:1/file", 100).end(); // (before there is one, or after it: nothing happens)
		}
	}
}
"""

if shutil.which("javac") is None or shutil.which("java") is None:
    print("no Java")
    sys.exit(77)
work = tempfile.mkdtemp(prefix="kytylink-java-")
try:
    with open(work + "/FetchTest.java", "w") as f:
        f.write(TEST)
    subprocess.run(["javac", "-d", work, JAVA, work + "/FetchTest.java"], check=True, timeout=60)
    done = subprocess.run(["java", "-cp", work, "kytylink.app.FetchTest"], capture_output=True, text=True, timeout=60)
finally:
    shutil.rmtree(work, ignore_errors=True)
print((done.stdout + done.stderr).strip())
sys.exit(0 if done.stdout.strip() == "ended" else 1)
