package kytylink.app;

import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;

import javax.net.ssl.HttpsURLConnection;

/**
 * One small file from the internet, for app/update/fetchAndroid.cpp, which asks every now and then how far it is. In a thread of its own that nobody waits for: a system's call for a name cannot be ended. All else is, with the connection.
 * The request says "KytyLink" and nothing else of the app or the headset; by itself Android would name the headset's model and version there. There is no CookieHandler in this app, so no cookies are kept or sent.
 */
final class Fetch implements Runnable {
	static final int WORKS = 0;
	static final int ALL = 1;
	static final int NO_CONNECTION = 2;
	static final int NOT_THERE = 3;
	static final int TOO_LARGE = 4;

	private static final int MOST_SENT_ON = 3;

	private final String address;
	private final int most;
	private volatile int state = WORKS;
	private volatile boolean ended;
	private volatile HttpURLConnection connection; // the one that it waits for
	private byte[] bytes = new byte[0]; // written before `state`, read after it

	private Fetch(String address, int most) {
		this.address = address;
		this.most = most;
	}

	static Fetch begin(String address, int most) {
		Fetch fetch = new Fetch(address, most);
		Thread thread = new Thread(fetch, "kl-fetch");
		thread.setDaemon(true);
		thread.start();
		return fetch;
	}

	int state() {
		return state;
	}

	byte[] bytes() {
		return bytes;
	}

	void end() {
		ended = true;
		HttpURLConnection now = connection;
		if (now != null) {
			try {
				now.disconnect();
			} catch (RuntimeException e) { // it was just ending by itself, in the other thread
				return;
			}
		}
	}

	@Override
	public void run() {
		int result = NO_CONNECTION;
		try {
			result = get();
		} catch (Exception e) { // no network, no name, no good certificate: all the same to who asked
			result = NO_CONNECTION;
		}
		state = result;
	}

	private int get() throws Exception {
		URL url = new URL(address);
		for (int sent = 0; sent <= MOST_SENT_ON && !ended; sent++) {
			if (!"https".equalsIgnoreCase(url.getProtocol())) {
				return NO_CONNECTION;
			}
			HttpURLConnection connection = (HttpsURLConnection) url.openConnection();
			this.connection = connection;
			try {
				if (ended) { // (looked at after the line before, as end() does it the other way around)
					return NO_CONNECTION;
				}
				connection.setInstanceFollowRedirects(false); // by hand: so each address is looked at, and each request says the same
				connection.setConnectTimeout(20000);
				connection.setReadTimeout(30000);
				connection.setUseCaches(false);
				connection.setRequestProperty("User-Agent", "KytyLink");
				connection.setRequestProperty("Accept", "*/*");
				connection.setRequestProperty("Accept-Encoding", "identity");
				int answer = connection.getResponseCode();
				if (answer == 301 || answer == 302 || answer == 303 || answer == 307 || answer == 308) {
					String to = connection.getHeaderField("Location");
					if (to == null) {
						return NO_CONNECTION;
					}
					url = new URL(url, to);
					continue;
				}
				if (answer != 200) {
					return answer == 404 || answer == 410 ? NOT_THERE : NO_CONNECTION;
				}
				return read(connection);
			} finally {
				connection.disconnect();
			}
		}
		return NO_CONNECTION;
	}

	private int read(HttpURLConnection connection) throws Exception {
		ByteArrayOutputStream all = new ByteArrayOutputStream();
		byte[] piece = new byte[4096];
		try (InputStream in = connection.getInputStream()) {
			for (int got = in.read(piece); got >= 0; got = in.read(piece)) {
				if (ended) {
					return NO_CONNECTION;
				}
				if (all.size() + got > most) {
					return TOO_LARGE;
				}
				all.write(piece, 0, got);
			}
		}
		bytes = all.toByteArray();
		return ALL;
	}
}
