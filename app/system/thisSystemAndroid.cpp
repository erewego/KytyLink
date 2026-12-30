#include "app/system/thisSystem.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_system.h>

#include <dlfcn.h>
#include <jni.h>
#include <sys/system_properties.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace KytyLink::ThisSystem {

namespace {

std::string Property(const char* name) {
	std::array<char, PROP_VALUE_MAX> value = {};
	__system_property_get(name, value.data());
	return value.data();
}

// Android has it as an object that is taken once and held or not.
class WifiLock {
public:
	void Hold(bool held) {
		auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
		if (env == nullptr || env->PushLocalFrame(16) != JNI_OK) {
			return;
		}
		if (m_lock == nullptr) {
			Make(*env);
		}
		if (m_lock != nullptr) {
			env->CallVoidMethod(m_lock, env->GetMethodID(env->GetObjectClass(m_lock), held ? "acquire" : "release", "()V"));
			Failed(*env); // without the right to it the app goes on
		}
		env->PopLocalFrame(nullptr);
	}

private:
	static bool Failed(JNIEnv& env) {
		const bool failed = env.ExceptionCheck() == JNI_TRUE;
		if (failed) {
			env.ExceptionClear();
		}
		return failed;
	}
	void Make(JNIEnv& env) {
		auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());
		if (activity == nullptr) {
			return;
		}
		const jclass    context = env.GetObjectClass(activity);
		const jmethodID service = env.GetMethodID(context, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;");
		const jobject   wifi    = service != nullptr ? env.CallObjectMethod(activity, service, env.NewStringUTF("wifi")) : nullptr;
		if (Failed(env) || wifi == nullptr) {
			return;
		}
		constexpr jint  LOW_LATENCY = 4; // WIFI_MODE_FULL_LOW_LATENCY: only while the app is in front, which is what is wanted
		const jmethodID create      = env.GetMethodID(env.GetObjectClass(wifi), "createWifiLock", "(ILjava/lang/String;)Landroid/net/wifi/WifiManager$WifiLock;");
		const jobject   lock        = create != nullptr ? env.CallObjectMethod(wifi, create, LOW_LATENCY, env.NewStringUTF("kytylink")) : nullptr;
		if (Failed(env) || lock == nullptr) {
			return;
		}
		env.CallVoidMethod(lock, env.GetMethodID(env.GetObjectClass(lock), "setReferenceCounted", "(Z)V"), JNI_FALSE); // held or not, and not counted
		Failed(env);
		m_lock = env.NewGlobalRef(lock);
	}

	jobject m_lock = nullptr;
};

} // namespace

std::string Switch(const char* name) {
	std::string property = "debug.kytylink.";
	for (const char* c = name + std::strlen("KYTYLINK_"); *c != '\0'; c++) {
		property += *c >= 'A' && *c <= 'Z' ? static_cast<char>(*c - 'A' + 'a') : *c;
	}
	return Property(property.c_str());
}

std::filesystem::path OpenFolder() {
	const char* folder = SDL_GetAndroidExternalStoragePath(); // Android/data/<app>/files, for which no right is needed
	return folder != nullptr ? std::filesystem::path(folder) : OwnFolder();
}

std::string Shown(const std::filesystem::path& file) {
	const std::string text = file.string();
	const size_t      from = text.find("Android/data/"); // a computer shows it from here on
	return from != std::string::npos ? text.substr(from) : text;
}

std::string Model() {
	return Property("ro.product.manufacturer") + " " + Property("ro.product.model") + " (" + Property("ro.product.device") + ", " + Property("ro.soc.model") + ")";
}

std::string Version() {
	const std::string own = Property("ro.vros.build.version"); // Meta's own number
	return "Android " + Property("ro.build.version.release") + ", API " + Property("ro.build.version.sdk") + ", build " + Property("ro.build.display.id") + " " +
	       Property("ro.build.version.incremental") + (own.empty() ? "" : ", Horizon OS " + own);
}

std::string Edition() {
	return {};
}

std::string Heat() {
	void* const lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL); // the first version that we run on has none of these yet
	if (lib == nullptr) {
		return {};
	}
	const auto  acquire = reinterpret_cast<void* (*)()>(dlsym(lib, "AThermal_acquireManager"));
	const auto  release = reinterpret_cast<void (*)(void*)>(dlsym(lib, "AThermal_releaseManager"));
	const auto  status  = reinterpret_cast<int (*)(void*)>(dlsym(lib, "AThermal_getCurrentThermalStatus"));
	const auto  room    = reinterpret_cast<float (*)(void*, int)>(dlsym(lib, "AThermal_getThermalHeadroom"));
	std::string text;
	if (void* const manager = acquire != nullptr && release != nullptr && status != nullptr ? acquire() : nullptr; manager != nullptr) {
		constexpr std::array<const char*, 7> NAMES = {"none", "light", "moderate", "severe", "critical", "emergency", "shutdown"};
		const int                            now   = status(manager);
		text = std::string("slowed down for heat: ") + (now >= 0 && now < static_cast<int>(NAMES.size()) ? NAMES[static_cast<size_t>(now)] : "not known");
		if (const float share = room != nullptr ? room(manager, 0) : NAN; std::isfinite(share)) {
			std::array<char, 40> more;
			std::snprintf(more.data(), more.size(), ", %.2f of the way to severe", static_cast<double>(share));
			text += more.data();
		}
		release(manager);
	}
	dlclose(lib);
	return text;
}

std::optional<ScreenLight> LightOf(void* /*monitor*/) { // a headset's pictures are SDR
	return std::nullopt;
}

std::string DeviceName() {
	const std::string model = Property("ro.product.model");
	return model.empty() ? "KytyLink" : model;
}

void ShowFault(const char* why) {
	SDL_ShowAndroidToast(why, 1, -1, 0, 0); // a box would wait for a finger that is not there
}

void KeepWifiAwake(bool awake) {
	static WifiLock lock;
	static bool     held = false;
	if (awake != held) {
		held = awake;
		lock.Hold(awake);
	}
}

} // namespace KytyLink::ThisSystem
