package kytylink.app;

import org.libsdl.app.SDLActivity;

/** SDL's activity, which starts the program (app/main.cpp) in a thread of its own. The picture is not in its window: that goes to OpenXR. */
public final class KytyLinkActivity extends SDLActivity {
	@Override
	protected String[] getLibraries() {
		return new String[] {"pyrowave-shared", "main"};
	}

	// For the program, whose own threads find this class by the activity and no other one of the app's (app/update/fetchAndroid.cpp).
	static Object fetch(String address, int most) {
		return Fetch.begin(address, most);
	}

	// The next start begins with nothing left of this one.
	@Override
	protected void onDestroy() {
		super.onDestroy();
		if (isFinishing()) {
			System.exit(0);
		}
	}
}
