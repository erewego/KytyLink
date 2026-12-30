#include "app/system/thisSystem.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <cstdlib>

namespace KytyLink::ThisSystem {

namespace {

std::string FromRegistry(const char* key, const char* name) {
	std::array<char, 256> text  = {};
	auto                  bytes = static_cast<DWORD>(text.size() - 1);
	return RegGetValueA(HKEY_LOCAL_MACHINE, key, name, RRF_RT_REG_SZ, nullptr, text.data(), &bytes) == ERROR_SUCCESS ? text.data() : "";
}

} // namespace

std::string Model() {
	const std::string maker = FromRegistry("HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemManufacturer");
	const std::string model = FromRegistry("HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName");
	return maker + (maker.empty() || model.empty() ? "" : " ") + model;
}

std::string Version() {
	constexpr const char* KEY   = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
	const std::string     build = FromRegistry(KEY, "CurrentBuildNumber");
	const std::string     named = FromRegistry(KEY, "DisplayVersion");
	return std::string(std::atoi(build.c_str()) >= 22000 ? "Windows 11" : "Windows 10") + (named.empty() ? "" : " " + named) + ", build " + build; // (its own name for 11 is 10)
}

std::string Edition() {
	return {};
}

// (By DXGI, which has them of the screen itself, or of Windows' own calibration for it.)
std::optional<ScreenLight> LightOf(void* monitor) {
	using Microsoft::WRL::ComPtr;
	ComPtr<IDXGIFactory1> factory;
	if (monitor == nullptr || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
		return std::nullopt;
	}
	ComPtr<IDXGIAdapter1> adapter;
	for (UINT a = 0; SUCCEEDED(factory->EnumAdapters1(a, &adapter)); a++) {
		ComPtr<IDXGIOutput> output;
		for (UINT o = 0; SUCCEEDED(adapter->EnumOutputs(o, &output)); o++) {
			ComPtr<IDXGIOutput6> more;
			DXGI_OUTPUT_DESC1    is;
			if (SUCCEEDED(output.As(&more)) && SUCCEEDED(more->GetDesc1(&is)) && is.Monitor == static_cast<HMONITOR>(monitor)) {
				return LightOfNits(is.MaxLuminance, is.MaxFullFrameLuminance, is.MinLuminance);
			}
		}
	}
	return std::nullopt;
}

std::string DeviceName() {
	std::array<char, 256> name = {};
	const DWORD           size = GetEnvironmentVariableA("COMPUTERNAME", name.data(), static_cast<DWORD>(name.size()));
	return size != 0 && size < name.size() ? name.data() : "KytyLink";
}

} // namespace KytyLink::ThisSystem
