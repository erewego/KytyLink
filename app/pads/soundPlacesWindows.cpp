#include "app/pads/soundPlaces.h"

#include <SDL3/SDL_audio.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <initguid.h>
// (after initguid.h: this file is where these numbers are)
#include <mmdeviceapi.h>

#include <functiondiscoverykeys_devpkey.h>

#include <cfgmgr32.h>
#include <devpkey.h>

#include <array>
#include <cstring>
#include <cwchar>

namespace KytyLink {

namespace {

static_assert(sizeof(GUID) == sizeof(BoxId));

BoxId From(const GUID& guid) {
	BoxId box;
	std::memcpy(box.data(), &guid, sizeof(guid));
	return box;
}

template <typename T>
class Com {
public:
	Com() = default;
	~Com() {
		if (m_it != nullptr) {
			m_it->Release();
		}
	}
	Com(const Com&)            = delete;
	Com& operator=(const Com&) = delete;

	T** Put() { return &m_it; }
	T*  operator->() const { return m_it; }

private:
	T* m_it = nullptr;
};

struct Value {
	PROPVARIANT it;

	Value() { PropVariantInit(&it); }
	~Value() { PropVariantClear(&it); }
	Value(const Value&)            = delete;
	Value& operator=(const Value&) = delete;
};

bool SameName(const wchar_t* theirs, const char* sdls) {
	wchar_t name[256];
	return MultiByteToWideChar(CP_UTF8, 0, sdls, -1, name, 256) != 0 && std::wcscmp(name, theirs) == 0;
}

} // namespace

BoxId SystemBoxOfPad(const char* path) {
	wchar_t     wide[512];
	wchar_t     node[MAX_DEVICE_ID_LEN];
	ULONG       size = sizeof(node);
	DEVPROPTYPE type = 0;
	DEVINST     device = 0;
	GUID        box    = {};
	if (MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 512) == 0 ||
	    CM_Get_Device_Interface_PropertyW(wide, &DEVPKEY_Device_InstanceId, &type, reinterpret_cast<BYTE*>(node), &size, 0) != CR_SUCCESS ||
	    CM_Locate_DevNodeW(&device, node, CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) {
		return {};
	}
	size = sizeof(box);
	return CM_Get_DevNode_PropertyW(device, &DEVPKEY_Device_ContainerId, &type, reinterpret_cast<BYTE*>(&box), &size, 0) == CR_SUCCESS &&
	               type == DEVPROP_TYPE_GUID
	           ? From(box)
	           : BoxId {};
}

// SDL names a device as Windows does, and that is all that leads from its number to Windows'. Where two have the same name it is not known which is which.
void SystemBoxesOfDevices(std::span<SoundDevice> devices) {
	const HRESULT begun = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // (may be there already, for another kind of thread: that does as well)
	{
		Com<IMMDeviceEnumerator> system;
		if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(system.Put())))) {
			for (const bool recording: {false, true}) {
				Com<IMMDeviceCollection> all;
				UINT                     count = 0;
				if (FAILED(system->EnumAudioEndpoints(recording ? eCapture : eRender, DEVICE_STATE_ACTIVE, all.Put())) || FAILED(all->GetCount(&count))) {
					continue;
				}
				std::array<int, SoundPlaces::MOST> same = {}; // how many of Windows' have this one's name
				for (UINT i = 0; i < count; i++) {
					Com<IMMDevice>      one;
					Com<IPropertyStore> about;
					Value               name, box;
					if (FAILED(all->Item(i, one.Put())) || FAILED(one->OpenPropertyStore(STGM_READ, about.Put())) ||
					    FAILED(about->GetValue(PKEY_Device_FriendlyName, &name.it)) || name.it.vt != VT_LPWSTR) {
						continue;
					}
					const bool known = SUCCEEDED(about->GetValue(PKEY_Device_ContainerId, &box.it)) && box.it.vt == VT_CLSID && box.it.puuid != nullptr;
					for (size_t d = 0; d < devices.size() && d < same.size(); d++) {
						const char* sdls = devices[d].recording == recording ? SDL_GetAudioDeviceName(devices[d].id) : nullptr;
						if (sdls != nullptr && SameName(name.it.pwszVal, sdls)) {
							devices[d].box = ++same[d] == 1 && known ? From(*box.it.puuid) : BoxId {};
						}
					}
				}
			}
		}
	}
	if (SUCCEEDED(begun)) {
		CoUninitialize();
	}
}

} // namespace KytyLink
