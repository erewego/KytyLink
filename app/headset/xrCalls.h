#ifndef KYTYLINK_APP_HEADSET_XRCALLS_H_
#define KYTYLINK_APP_HEADSET_XRCALLS_H_

#include <volk.h>

#ifndef XR_NO_PROTOTYPES
#define XR_NO_PROTOTYPES
#endif
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <string>

namespace KytyLink {

// The way to a headset's runtime: from it come all calls.
using XrWay = PFN_xrGetInstanceProcAddr;

#define KYTYLINK_XR_CALLS(X)                                                                                                                                 \
	X(AcquireSwapchainImage) X(ApplyHapticFeedback) X(AttachSessionActionSets) X(BeginFrame) X(BeginSession) X(CreateAction) X(CreateActionSet)              \
	X(CreateActionSpace) X(CreateReferenceSpace) X(CreateSession) X(CreateSwapchain) X(DestroyInstance) X(DestroySession) X(DestroySpace)                    \
	X(DestroySwapchain) X(EndFrame) X(EndSession) X(EnumerateEnvironmentBlendModes) X(EnumerateSwapchainFormats) X(EnumerateSwapchainImages)                 \
	X(EnumerateViewConfigurationViews) X(GetActionStateBoolean) X(GetActionStateFloat) X(GetActionStatePose) X(GetActionStateVector2f)                       \
	X(GetCurrentInteractionProfile) X(GetInstanceProperties) X(GetSystem) X(GetSystemProperties) X(GetVulkanDeviceExtensionsKHR)                             \
	X(GetVulkanGraphicsDeviceKHR) X(GetVulkanGraphicsRequirementsKHR) X(GetVulkanInstanceExtensionsKHR) X(LocateSpace) X(LocateViews) X(PathToString)        \
	X(PollEvent) X(ReleaseSwapchainImage) X(ResultToString) X(StopHapticFeedback) X(StringToPath) X(SuggestInteractionProfileBindings) X(SyncActions)        \
	X(WaitFrame) X(WaitSwapchainImage)

// These may be missing: they come with extensions, or are for the report alone.
#define KYTYLINK_XR_MAY_CALL(X)                                                                                                                              \
	X(CreateRenderModelAssetEXT) X(CreateRenderModelEXT) X(CreateRenderModelSpaceEXT) X(DestroyRenderModelAssetEXT) X(DestroyRenderModelEXT)                 \
	X(EnumerateColorSpacesSONY) X(EnumerateDisplayRefreshRatesFB) X(EnumerateInteractionRenderModelIdsEXT) X(EnumerateRenderModelPathsFB)                    \
	X(GetDisplayRefreshRateFB) X(GetReferenceSpaceBoundsRect) X(GetRenderModelAssetDataEXT) X(GetRenderModelAssetPropertiesEXT)                              \
	X(GetRenderModelPoseTopLevelUserPathEXT) X(GetRenderModelPropertiesEXT) X(GetRenderModelPropertiesFB) X(GetRenderModelStateEXT) X(LoadRenderModelFB)      \
	X(PerfSettingsSetPerformanceLevelEXT) X(RequestDisplayRefreshRateFB) X(SetColorSpaceFB) X(SetHdrMetadataSONY)

struct XrCalls {
	// These two are there before there is an instance.
	PFN_xrEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties = nullptr;
	PFN_xrCreateInstance                       CreateInstance                       = nullptr;
#define KYTYLINK_XR_CALL(name) PFN_xr##name name = nullptr;
	KYTYLINK_XR_CALLS(KYTYLINK_XR_CALL)
	KYTYLINK_XR_MAY_CALL(KYTYLINK_XR_CALL)
#undef KYTYLINK_XR_CALL

	// False: something is missing.
	bool Find(XrWay way);
	bool Find(XrWay way, XrInstance instance);
	// The name of what went wrong.
	std::string Name(XrInstance instance, XrResult result) const;
};

} // namespace KytyLink

#endif // KYTYLINK_APP_HEADSET_XRCALLS_H_
