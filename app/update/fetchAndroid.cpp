// Android: what Java has for it (packages/quest/java/kytylink/app/Fetch.java), because nothing that an app in C++ may use speaks HTTPS there.
#include "app/update/fetcher.h"

#include <SDL3/SDL_system.h>

#include <jni.h>

#include <algorithm>
#include <chrono>
#include <limits>
#include <thread>
#include <vector>

namespace KytyLink {

namespace {

constexpr auto LOOK = std::chrono::milliseconds(50);

// Fetch.java
constexpr jint WORKS     = 0;
constexpr jint ALL       = 1;
constexpr jint NOT_THERE = 3;
constexpr jint TOO_LARGE = 4;

// The names that this thread was given are gone when it is.
struct Frame {
	JNIEnv* env;

	explicit Frame(JNIEnv* in): env(in != nullptr && in->PushLocalFrame(16) == JNI_OK ? in : nullptr) {}
	~Frame() { env != nullptr ? env->PopLocalFrame(nullptr) : nullptr; }
	Frame(const Frame&)            = delete;
	Frame& operator=(const Frame&) = delete;

	[[nodiscard]] bool Failed() const {
		const bool failed = env->ExceptionCheck() == JNI_TRUE;
		failed ? env->ExceptionClear() : void();
		return failed;
	}
};

class AndroidFetcher final: public Fetcher {
public:
	Got Get(const std::string& address, uint64_t most, const Take& take, const std::atomic<bool>& stop) override {
		const Frame frame(static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv()));
		auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());
		if (frame.env == nullptr || activity == nullptr) {
			return Got::NoConnection;
		}
		JNIEnv&         env   = *frame.env;
		const jclass    own   = env.GetObjectClass(activity);
		const jmethodID begin = env.GetStaticMethodID(own, "fetch", "(Ljava/lang/String;I)Ljava/lang/Object;");
		const jobject   fetch = begin == nullptr ? nullptr : env.CallStaticObjectMethod(own, begin, env.NewStringUTF(address.c_str()), static_cast<jint>(std::min<uint64_t>(most, std::numeric_limits<jint>::max())));
		if (frame.Failed() || fetch == nullptr) {
			return Got::NoConnection;
		}
		const jclass    kind  = env.GetObjectClass(fetch);
		const jmethodID state = env.GetMethodID(kind, "state", "()I");
		const jmethodID bytes = state == nullptr ? nullptr : env.GetMethodID(kind, "bytes", "()[B");
		const jmethodID end   = bytes == nullptr ? nullptr : env.GetMethodID(kind, "end", "()V");
		if (frame.Failed() || end == nullptr) {
			return Got::NoConnection;
		}
		jint is = WORKS;
		while (!stop && (is = env.CallIntMethod(fetch, state)) == WORKS && !frame.Failed()) {
			std::this_thread::sleep_for(LOOK);
		}
		if (stop) {
			env.CallVoidMethod(fetch, end);
			static_cast<void>(frame.Failed()); // (nothing may be left over there)
			return Got::Stopped;
		}
		if (is != ALL) {
			return is == NOT_THERE ? Got::NotThere : is == TOO_LARGE ? Got::TooLarge : Got::NoConnection;
		}
		auto* const all = static_cast<jbyteArray>(env.CallObjectMethod(fetch, bytes));
		if (frame.Failed() || all == nullptr) {
			return Got::NoConnection;
		}
		std::vector<uint8_t> here(static_cast<size_t>(env.GetArrayLength(all)));
		env.GetByteArrayRegion(all, 0, static_cast<jsize>(here.size()), reinterpret_cast<jbyte*>(here.data()));
		return frame.Failed() ? Got::NoConnection : here.empty() || take(here) ? Got::All : Got::NotTaken;
	}
};

} // namespace

std::unique_ptr<Fetcher> MakeFetcher(const FetcherSettings& /*settings*/) {
	return std::make_unique<AndroidFetcher>();
}

} // namespace KytyLink
