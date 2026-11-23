/*=============================================================================
	UT3GLPresentVulkan.cpp: an HDR frame shown through a Vulkan swap chain (UT3HDR.h, UT3GLPresent.cpp).

	OpenGL has no window surface that takes HDR10 or scRGB; Vulkan's window system integration has, on Windows, on
	Wayland and under gamescope. The renderer stays OpenGL: this presenter only owns the window's swap chain, takes
	the encoded frame and shows it. Nothing of Vulkan is linked: the library is loaded through SDL, and only when
	HDR output is asked for; when it, a device or an HDR surface is missing, the reason is given and the frame is
	shown through OpenGL as ever.

	The frame is passed as pixels: the renderer reads its encoded image back into a buffer of this presenter's, which
	is copied to the swap chain's image.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

#if UT3_WITH_HDR && UT3_WITH_VULKAN_PRESENT && !PLATFORM_WEB

#define VK_NO_PROTOTYPES
#include "vulkan/vulkan.h"
#include "SDL_vulkan.h"

/*-----------------------------------------------------------------------------
	Vulkan's functions, looked up when the instance and the device exist.
-----------------------------------------------------------------------------*/

#define VK_INSTANCE_FUNCTIONS(F) \
	F(DestroyInstance) F(EnumeratePhysicalDevices) F(GetPhysicalDeviceProperties) F(GetPhysicalDeviceQueueFamilyProperties) \
	F(GetPhysicalDeviceMemoryProperties) F(EnumerateDeviceExtensionProperties) F(CreateDevice) F(GetDeviceProcAddr) \
	F(DestroySurfaceKHR) F(GetPhysicalDeviceSurfaceSupportKHR) F(GetPhysicalDeviceSurfaceCapabilitiesKHR) \
	F(GetPhysicalDeviceSurfaceFormatsKHR) F(GetPhysicalDeviceSurfacePresentModesKHR)

#define VK_DEVICE_FUNCTIONS(F) \
	F(DestroyDevice) F(GetDeviceQueue) F(DeviceWaitIdle) \
	F(CreateSwapchainKHR) F(DestroySwapchainKHR) F(GetSwapchainImagesKHR) F(AcquireNextImageKHR) F(QueuePresentKHR) \
	F(CreateCommandPool) F(DestroyCommandPool) F(AllocateCommandBuffers) F(BeginCommandBuffer) F(EndCommandBuffer) \
	F(ResetCommandBuffer) F(QueueSubmit) \
	F(CreateSemaphore) F(DestroySemaphore) F(CreateFence) F(DestroyFence) F(WaitForFences) F(ResetFences) \
	F(CreateBuffer) F(DestroyBuffer) F(GetBufferMemoryRequirements) F(AllocateMemory) F(FreeMemory) F(BindBufferMemory) \
	F(MapMemory) F(UnmapMemory) F(CmdPipelineBarrier) F(CmdCopyBufferToImage)

struct FVulkanFunctions
{
	PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
	PFN_vkCreateInstance CreateInstance;
	PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties;
#define F(Name) PFN_vk##Name Name;
	VK_INSTANCE_FUNCTIONS(F)
	VK_DEVICE_FUNCTIONS(F)
#undef F
	/** VK_EXT_hdr_metadata, where the device has it */
	PFN_vkSetHdrMetadataEXT SetHdrMetadataEXT;
};

/*-----------------------------------------------------------------------------
	The presenter.
-----------------------------------------------------------------------------*/

class FVulkanHDRPresenter : public FOpenGLHDRPresenter
{
public:

	FVulkanHDRPresenter()
		:	bLibraryLoaded(FALSE)
		,	Instance(VK_NULL_HANDLE)
		,	PhysicalDevice(VK_NULL_HANDLE)
		,	Device(VK_NULL_HANDLE)
		,	Queue(VK_NULL_HANDLE)
		,	QueueFamily(0)
		,	CommandPool(VK_NULL_HANDLE)
		,	CommandBuffer(VK_NULL_HANDLE)
		,	Output(HDRO_None)
		,	bHdrMetadata(FALSE)
	{
		appMemzero(&Vk,sizeof(Vk));
		appMemzero(&SurfaceFormat,sizeof(SurfaceFormat));
	}

	virtual ~FVulkanHDRPresenter()
	{
		while( Windows.Num() )
		{
			DestroyWindowState(Windows.Num() - 1);
		}
		if( Device )
		{
			Vk.DeviceWaitIdle(Device);
			if( CommandPool )
			{
				Vk.DestroyCommandPool(Device,CommandPool,NULL);
			}
			Vk.DestroyDevice(Device,NULL);
		}
		if( Instance )
		{
			Vk.DestroyInstance(Instance,NULL);
		}
		if( bLibraryLoaded )
		{
			SDL_Vulkan_UnloadLibrary();
		}
	}

	/**
	 * Finds out, with a window nobody sees, whether this display takes the output that is asked for, and makes the
	 * instance and the device.
	 * @param WantedOutput - EHDRWantedOutput; HDRW_Preview: an SDR surface, for trying the presenter itself
	 * @return FALSE with the reason when it does not
	 */
	UBOOL Init(INT WantedOutput,FString& OutReason);

	// FOpenGLHDRPresenter
	virtual EHDROutput GetOutput() const { return Output; }
	virtual const TCHAR* GetDescription() const { return *Description; }
	virtual DWORD GetWindowFlags() const { return SDL_WINDOW_VULKAN; }
	virtual void GetImageFormat(GLenum& OutInternalFormat,GLenum& OutFormat,GLenum& OutType,INT& OutBytesPerPixel) const;
	virtual UBOOL BeginFrame(SDL_Window* Window,UBOOL bVSync,INT& OutSizeX,INT& OutSizeY);
	virtual void* GetPixelBuffer(SDL_Window* Window);
	virtual void EndFrame(SDL_Window* Window);
	virtual void OnWindowClosing(SDL_Window* Window);

private:

	/** What one window is shown through. */
	struct FWindowState
	{
		SDL_Window*			Window;
		VkSurfaceKHR		Surface;
		VkSwapchainKHR		Swapchain;
		VkExtent2D			Extent;
		TArray<VkImage>		Images;
		UBOOL				bVSync;
		/** The swap chain no longer fits the window: made again before the next frame. */
		UBOOL				bStale;
		/** The frame's pixels on their way to a swap chain image. */
		VkBuffer			Buffer;
		VkDeviceMemory		BufferMemory;
		VkDeviceSize		BufferSize;
		void*				BufferPixels;
		VkSemaphore			AcquireSemaphore;
		VkSemaphore			SubmitSemaphore;
		VkFence				Fence;
		UBOOL				bSubmitted;
		/** The settings the display was last told (VK_EXT_hdr_metadata). */
		FLOAT				MetadataMaxBrightness;
		/** The window's size in pixels when the swap chain was made. */
		INT					DrawableSizeX, DrawableSizeY;

		FWindowState()
			:	Window(NULL), Surface(VK_NULL_HANDLE), Swapchain(VK_NULL_HANDLE), bVSync(FALSE), bStale(FALSE)
			,	Buffer(VK_NULL_HANDLE), BufferMemory(VK_NULL_HANDLE), BufferSize(0), BufferPixels(NULL)
			,	AcquireSemaphore(VK_NULL_HANDLE), SubmitSemaphore(VK_NULL_HANDLE), Fence(VK_NULL_HANDLE), bSubmitted(FALSE)
			,	MetadataMaxBrightness(0.0f), DrawableSizeX(0), DrawableSizeY(0)
		{
			Extent.width = Extent.height = 0;
		}
	};

	INT FindWindowState(SDL_Window* Window) const
	{
		for( INT Index = 0; Index < Windows.Num(); Index++ )
		{
			if( Windows(Index).Window == Window )
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	UBOOL CreateSwapchain(FWindowState& State,UBOOL bVSync);
	void DestroyWindowState(INT Index);
	void WaitForFrame(FWindowState& State);
	void SetMetadata(FWindowState& State);
	static UBOOL PickFormat(const TArray<VkSurfaceFormatKHR>& Formats,INT WantedOutput,VkSurfaceFormatKHR& OutFormat,EHDROutput& OutOutput);

	FVulkanFunctions		Vk;
	UBOOL					bLibraryLoaded;
	VkInstance				Instance;
	VkPhysicalDevice		PhysicalDevice;
	VkDevice				Device;
	VkQueue					Queue;
	uint32_t				QueueFamily;
	VkCommandPool			CommandPool;
	VkCommandBuffer			CommandBuffer;
	/** The surface format and colour space every window's swap chain is made with. */
	VkSurfaceFormatKHR		SurfaceFormat;
	EHDROutput				Output;
	UBOOL					bHdrMetadata;
	FString					Description;
	TArray<FWindowState>	Windows;
};

static const TCHAR* VulkanResultText(VkResult Result)
{
	static TCHAR Text[32];
	appSprintf(Text,TEXT("VkResult %i"),(INT)Result);
	return Text;
}

UBOOL FVulkanHDRPresenter::PickFormat(const TArray<VkSurfaceFormatKHR>& Formats,INT WantedOutput,VkSurfaceFormatKHR& OutFormat,EHDROutput& OutOutput)
{
	// What each output is: its colour space and the formats that carry it, the first that is offered wins.
	struct { EHDROutput Output; VkColorSpaceKHR ColorSpace; VkFormat Formats[2]; } Kinds[] =
	{
		{ HDRO_HDR10,	VK_COLOR_SPACE_HDR10_ST2084_EXT,			{ VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_FORMAT_A2R10G10B10_UNORM_PACK32 } },
		{ HDRO_scRGB,	VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT,	{ VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_UNDEFINED } },
		{ HDRO_Preview,	VK_COLOR_SPACE_SRGB_NONLINEAR_KHR,			{ VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM } },
	};
	for( INT KindIndex = 0; KindIndex < ARRAY_COUNT(Kinds); KindIndex++ )
	{
		const UBOOL bAsked =
			WantedOutput == HDRW_Auto	? Kinds[KindIndex].Output != HDRO_Preview :
			WantedOutput == HDRW_HDR10	? Kinds[KindIndex].Output == HDRO_HDR10 :
			WantedOutput == HDRW_scRGB	? Kinds[KindIndex].Output == HDRO_scRGB :
										  Kinds[KindIndex].Output == HDRO_Preview;
		for( INT FormatIndex = 0; bAsked && FormatIndex < 2; FormatIndex++ )
		{
			for( INT Index = 0; Index < Formats.Num(); Index++ )
			{
				if( Formats(Index).colorSpace == Kinds[KindIndex].ColorSpace && Formats(Index).format == Kinds[KindIndex].Formats[FormatIndex]
					&& Formats(Index).format != VK_FORMAT_UNDEFINED )
				{
					OutFormat = Formats(Index);
					OutOutput = Kinds[KindIndex].Output;
					return TRUE;
				}
			}
		}
	}
	return FALSE;
}

UBOOL FVulkanHDRPresenter::Init(INT WantedOutput,FString& OutReason)
{
	if( SDL_Vulkan_LoadLibrary(NULL) != 0 )
	{
		OutReason = FString::Printf(TEXT("no Vulkan library (%s)"),UTF8_TO_TCHAR(SDL_GetError()));
		return FALSE;
	}
	bLibraryLoaded = TRUE;
	Vk.GetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr();
	Vk.CreateInstance = (PFN_vkCreateInstance)Vk.GetInstanceProcAddr(VK_NULL_HANDLE,"vkCreateInstance");
	Vk.EnumerateInstanceExtensionProperties = (PFN_vkEnumerateInstanceExtensionProperties)Vk.GetInstanceProcAddr(VK_NULL_HANDLE,"vkEnumerateInstanceExtensionProperties");

	SDL_Window* ProbeWindow = SDL_CreateWindow("",0,0,16,16,SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
	if( !ProbeWindow )
	{
		OutReason = FString::Printf(TEXT("SDL makes no Vulkan window here (%s)"),UTF8_TO_TCHAR(SDL_GetError()));
		return FALSE;
	}
	const FString VideoDriver = UTF8_TO_TCHAR(SDL_GetCurrentVideoDriver());

	// The instance: what SDL's window needs, and the colour spaces beyond sRGB.
	unsigned int NumWindowExtensions = 0;
	SDL_Vulkan_GetInstanceExtensions(ProbeWindow,&NumWindowExtensions,NULL);
	TArray<const char*> InstanceExtensions;
	InstanceExtensions.Add(NumWindowExtensions);
	SDL_Vulkan_GetInstanceExtensions(ProbeWindow,&NumWindowExtensions,NumWindowExtensions ? &InstanceExtensions(0) : NULL);
	{
		uint32_t NumProperties = 0;
		Vk.EnumerateInstanceExtensionProperties(NULL,&NumProperties,NULL);
		TArray<VkExtensionProperties> Properties;
		Properties.Add(NumProperties);
		Vk.EnumerateInstanceExtensionProperties(NULL,&NumProperties,NumProperties ? &Properties(0) : NULL);
		for( INT Index = 0; Index < (INT)NumProperties; Index++ )
		{
			if( strcmp(Properties(Index).extensionName,VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME) == 0 )
			{
				InstanceExtensions.AddItem(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
			}
		}
	}
	VkApplicationInfo ApplicationInfo;
	appMemzero(&ApplicationInfo,sizeof(ApplicationInfo));
	ApplicationInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
	ApplicationInfo.pApplicationName = "UT3";
	ApplicationInfo.apiVersion = VK_API_VERSION_1_0;
	VkInstanceCreateInfo InstanceInfo;
	appMemzero(&InstanceInfo,sizeof(InstanceInfo));
	InstanceInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
	InstanceInfo.pApplicationInfo = &ApplicationInfo;
	InstanceInfo.enabledExtensionCount = InstanceExtensions.Num();
	InstanceInfo.ppEnabledExtensionNames = InstanceExtensions.Num() ? &InstanceExtensions(0) : NULL;
	VkResult Result = Vk.CreateInstance(&InstanceInfo,NULL,&Instance);
	if( Result != VK_SUCCESS )
	{
		Instance = VK_NULL_HANDLE;
		SDL_DestroyWindow(ProbeWindow);
		OutReason = FString::Printf(TEXT("no Vulkan instance (%s)"),VulkanResultText(Result));
		return FALSE;
	}
#define F(Name) Vk.Name = (PFN_vk##Name)Vk.GetInstanceProcAddr(Instance,"vk" #Name);
	VK_INSTANCE_FUNCTIONS(F)
#undef F

	VkSurfaceKHR ProbeSurface = VK_NULL_HANDLE;
	if( !SDL_Vulkan_CreateSurface(ProbeWindow,Instance,&ProbeSurface) )
	{
		SDL_DestroyWindow(ProbeWindow);
		OutReason = FString::Printf(TEXT("no Vulkan surface for a window (%s)"),UTF8_TO_TCHAR(SDL_GetError()));
		return FALSE;
	}

	// The device: one that shows on this display what is asked for; a graphics card before a software one, which
	// is taken only by name (-VKDEVICE=<part of its name>).
	FString WantedDeviceName;
	Parse(appCmdLine(),TEXT("VKDEVICE="),WantedDeviceName);
	uint32_t NumDevices = 0;
	Vk.EnumeratePhysicalDevices(Instance,&NumDevices,NULL);
	TArray<VkPhysicalDevice> Devices;
	Devices.Add(NumDevices);
	Vk.EnumeratePhysicalDevices(Instance,&NumDevices,NumDevices ? &Devices(0) : NULL);
	INT BestScore = 0;
	FString DevicesSeen;
	for( INT DeviceIndex = 0; DeviceIndex < (INT)NumDevices; DeviceIndex++ )
	{
		VkPhysicalDeviceProperties Properties;
		Vk.GetPhysicalDeviceProperties(Devices(DeviceIndex),&Properties);
		const FString Name = ANSI_TO_TCHAR(Properties.deviceName);

		// a queue that draws and shows on the surface
		uint32_t NumFamilies = 0;
		Vk.GetPhysicalDeviceQueueFamilyProperties(Devices(DeviceIndex),&NumFamilies,NULL);
		TArray<VkQueueFamilyProperties> Families;
		Families.Add(NumFamilies);
		Vk.GetPhysicalDeviceQueueFamilyProperties(Devices(DeviceIndex),&NumFamilies,NumFamilies ? &Families(0) : NULL);
		INT Family = INDEX_NONE;
		for( INT FamilyIndex = 0; FamilyIndex < (INT)NumFamilies && Family == INDEX_NONE; FamilyIndex++ )
		{
			VkBool32 bShows = VK_FALSE;
			Vk.GetPhysicalDeviceSurfaceSupportKHR(Devices(DeviceIndex),FamilyIndex,ProbeSurface,&bShows);
			if( bShows && (Families(FamilyIndex).queueFlags & VK_QUEUE_GRAPHICS_BIT) )
			{
				Family = FamilyIndex;
			}
		}

		uint32_t NumFormats = 0;
		TArray<VkSurfaceFormatKHR> Formats;
		if( Family != INDEX_NONE )
		{
			Vk.GetPhysicalDeviceSurfaceFormatsKHR(Devices(DeviceIndex),ProbeSurface,&NumFormats,NULL);
			Formats.Add(NumFormats);
			Vk.GetPhysicalDeviceSurfaceFormatsKHR(Devices(DeviceIndex),ProbeSurface,&NumFormats,NumFormats ? &Formats(0) : NULL);
		}
		VkSurfaceFormatKHR Format;
		EHDROutput FormatOutput = HDRO_None;
		const UBOOL bOffers = PickFormat(Formats,WantedOutput,Format,FormatOutput);
		DevicesSeen += FString::Printf(TEXT("%s%s: %s%s"),DevicesSeen.Len() ? TEXT("; ") : TEXT(""),*Name,
			Family == INDEX_NONE ? TEXT("does not show on this display") : bOffers ? HDRGetOutputName(FormatOutput) : TEXT("no such surface"),
			bOffers && Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? TEXT(", but it is a software device, taken only with -VKDEVICE=") : TEXT(""));

		INT Score =
			Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU	? 4 :
			Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU	? 3 :
			Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU	? 2 :
			Properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU			? 0 : 1;
		if( WantedDeviceName.Len() )
		{
			Score = Name.ToUpper().InStr(WantedDeviceName.ToUpper()) != INDEX_NONE ? 5 : 0;
		}
		if( bOffers && Score > BestScore )
		{
			BestScore = Score;
			PhysicalDevice = Devices(DeviceIndex);
			QueueFamily = Family;
			SurfaceFormat = Format;
			Output = FormatOutput;
			Description = FString::Printf(TEXT("a Vulkan swap chain of %s on SDL's %s driver"),*Name,*VideoDriver);
		}
	}
	Vk.DestroySurfaceKHR(Instance,ProbeSurface,NULL);
	SDL_DestroyWindow(ProbeWindow);
	if( !PhysicalDevice )
	{
		OutReason = FString::Printf(TEXT("no Vulkan device shows %s on this display with SDL's %s driver (%s)"),
			WantedOutput == HDRW_Preview ? TEXT("an SDR surface") : WantedOutput == HDRW_HDR10 ? TEXT("HDR10") : WantedOutput == HDRW_scRGB ? TEXT("scRGB") : TEXT("HDR10 or scRGB"),
			*VideoDriver,DevicesSeen.Len() ? *DevicesSeen : TEXT("there is none"));
		return FALSE;
	}

	// The device, with the display's HDR metadata where it can be told.
	TArray<const char*> DeviceExtensions;
	DeviceExtensions.AddItem(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
	{
		uint32_t NumProperties = 0;
		Vk.EnumerateDeviceExtensionProperties(PhysicalDevice,NULL,&NumProperties,NULL);
		TArray<VkExtensionProperties> Properties;
		Properties.Add(NumProperties);
		Vk.EnumerateDeviceExtensionProperties(PhysicalDevice,NULL,&NumProperties,NumProperties ? &Properties(0) : NULL);
		for( INT Index = 0; Index < (INT)NumProperties; Index++ )
		{
			if( strcmp(Properties(Index).extensionName,VK_EXT_HDR_METADATA_EXTENSION_NAME) == 0 )
			{
				bHdrMetadata = TRUE;
				DeviceExtensions.AddItem(VK_EXT_HDR_METADATA_EXTENSION_NAME);
			}
		}
	}
	const float QueuePriority = 1.0f;
	VkDeviceQueueCreateInfo QueueInfo;
	appMemzero(&QueueInfo,sizeof(QueueInfo));
	QueueInfo.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
	QueueInfo.queueFamilyIndex = QueueFamily;
	QueueInfo.queueCount = 1;
	QueueInfo.pQueuePriorities = &QueuePriority;
	VkDeviceCreateInfo DeviceInfo;
	appMemzero(&DeviceInfo,sizeof(DeviceInfo));
	DeviceInfo.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
	DeviceInfo.queueCreateInfoCount = 1;
	DeviceInfo.pQueueCreateInfos = &QueueInfo;
	DeviceInfo.enabledExtensionCount = DeviceExtensions.Num();
	DeviceInfo.ppEnabledExtensionNames = &DeviceExtensions(0);
	Result = Vk.CreateDevice(PhysicalDevice,&DeviceInfo,NULL,&Device);
	if( Result != VK_SUCCESS )
	{
		Device = VK_NULL_HANDLE;
		OutReason = FString::Printf(TEXT("no Vulkan device (%s)"),VulkanResultText(Result));
		return FALSE;
	}
#define F(Name) Vk.Name = (PFN_vk##Name)Vk.GetDeviceProcAddr(Device,"vk" #Name);
	VK_DEVICE_FUNCTIONS(F)
#undef F
	if( bHdrMetadata )
	{
		Vk.SetHdrMetadataEXT = (PFN_vkSetHdrMetadataEXT)Vk.GetDeviceProcAddr(Device,"vkSetHdrMetadataEXT");
		bHdrMetadata = Vk.SetHdrMetadataEXT != NULL;
	}
	Vk.GetDeviceQueue(Device,QueueFamily,0,&Queue);

	VkCommandPoolCreateInfo PoolInfo;
	appMemzero(&PoolInfo,sizeof(PoolInfo));
	PoolInfo.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
	PoolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
	PoolInfo.queueFamilyIndex = QueueFamily;
	VkCommandBufferAllocateInfo AllocateInfo;
	appMemzero(&AllocateInfo,sizeof(AllocateInfo));
	AllocateInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
	AllocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
	AllocateInfo.commandBufferCount = 1;
	if( (Result = Vk.CreateCommandPool(Device,&PoolInfo,NULL,&CommandPool)) != VK_SUCCESS
		|| (AllocateInfo.commandPool = CommandPool, (Result = Vk.AllocateCommandBuffers(Device,&AllocateInfo,&CommandBuffer)) != VK_SUCCESS) )
	{
		OutReason = FString::Printf(TEXT("no Vulkan command buffer (%s)"),VulkanResultText(Result));
		return FALSE;
	}
	return TRUE;
}

void FVulkanHDRPresenter::GetImageFormat(GLenum& OutInternalFormat,GLenum& OutFormat,GLenum& OutType,INT& OutBytesPerPixel) const
{
	// What OpenGL draws and how its pixels are read so that they are the swap chain format's bytes.
	switch( SurfaceFormat.format )
	{
	case VK_FORMAT_A2B10G10R10_UNORM_PACK32:
		OutInternalFormat = GL_RGB10_A2; OutFormat = GL_RGBA; OutType = GL_UNSIGNED_INT_2_10_10_10_REV; OutBytesPerPixel = 4;
		break;
	case VK_FORMAT_A2R10G10B10_UNORM_PACK32:
		OutInternalFormat = GL_RGB10_A2; OutFormat = GL_BGRA; OutType = GL_UNSIGNED_INT_2_10_10_10_REV; OutBytesPerPixel = 4;
		break;
	case VK_FORMAT_R16G16B16A16_SFLOAT:
		OutInternalFormat = GL_RGBA16F; OutFormat = GL_RGBA; OutType = GL_HALF_FLOAT; OutBytesPerPixel = 8;
		break;
	case VK_FORMAT_R8G8B8A8_UNORM:
		OutInternalFormat = GL_RGBA8; OutFormat = GL_RGBA; OutType = GL_UNSIGNED_BYTE; OutBytesPerPixel = 4;
		break;
	default:
		OutInternalFormat = GL_RGBA8; OutFormat = GL_BGRA; OutType = GL_UNSIGNED_BYTE; OutBytesPerPixel = 4;
		break;
	}
}

void FVulkanHDRPresenter::WaitForFrame(FWindowState& State)
{
	if( State.bSubmitted )
	{
		Vk.WaitForFences(Device,1,&State.Fence,VK_TRUE,UINT64_MAX);
		Vk.ResetFences(Device,1,&State.Fence);
		State.bSubmitted = FALSE;
	}
}

void FVulkanHDRPresenter::SetMetadata(FWindowState& State)
{
	const FHDRSettings& Settings = HDRGetSettings();
	if( !bHdrMetadata || Output != HDRO_HDR10 || State.MetadataMaxBrightness == Settings.MaxBrightness )
	{
		return;
	}
	State.MetadataMaxBrightness = Settings.MaxBrightness;
	// The frame's colours are BT.709's inside BT.2020's, white D65; nothing in it is brighter than the peak.
	VkHdrMetadataEXT Metadata;
	appMemzero(&Metadata,sizeof(Metadata));
	Metadata.sType = VK_STRUCTURE_TYPE_HDR_METADATA_EXT;
	Metadata.displayPrimaryRed.x = 0.708f;		Metadata.displayPrimaryRed.y = 0.292f;
	Metadata.displayPrimaryGreen.x = 0.170f;	Metadata.displayPrimaryGreen.y = 0.797f;
	Metadata.displayPrimaryBlue.x = 0.131f;		Metadata.displayPrimaryBlue.y = 0.046f;
	Metadata.whitePoint.x = 0.3127f;			Metadata.whitePoint.y = 0.3290f;
	Metadata.maxLuminance = Max(Settings.MaxBrightness,Settings.PaperWhite);
	Metadata.minLuminance = 0.001f;
	Metadata.maxContentLightLevel = Metadata.maxLuminance;
	Metadata.maxFrameAverageLightLevel = Min(Settings.PaperWhite,Metadata.maxLuminance);
	Vk.SetHdrMetadataEXT(Device,1,&State.Swapchain,&Metadata);
}

UBOOL FVulkanHDRPresenter::CreateSwapchain(FWindowState& State,UBOOL bVSync)
{
	WaitForFrame(State);
	Vk.DeviceWaitIdle(Device);

	VkSurfaceCapabilitiesKHR Capabilities;
	if( Vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(PhysicalDevice,State.Surface,&Capabilities) != VK_SUCCESS )
	{
		return FALSE;
	}
	// (a surface that says no size takes the window's)
	VkExtent2D Extent = Capabilities.currentExtent;
	if( Extent.width == 0xFFFFFFFF )
	{
		INT DrawableSizeX = 0, DrawableSizeY = 0;
		SDL_Vulkan_GetDrawableSize(State.Window,&DrawableSizeX,&DrawableSizeY);
		Extent.width = Clamp<uint32_t>(DrawableSizeX,Capabilities.minImageExtent.width,Capabilities.maxImageExtent.width);
		Extent.height = Clamp<uint32_t>(DrawableSizeY,Capabilities.minImageExtent.height,Capabilities.maxImageExtent.height);
	}
	if( Extent.width == 0 || Extent.height == 0 || !(Capabilities.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) )
	{
		// (a minimised window; or a surface nothing can be copied to, which is told once)
		static UBOOL bToldNoCopy = FALSE;
		if( Extent.width && Extent.height && !bToldNoCopy )
		{
			bToldNoCopy = TRUE;
			debugf(NAME_Warning,TEXT("HDR: the window's Vulkan surface takes no copies: nothing is shown"));
		}
		return FALSE;
	}

	// Without the vertical sync: the frame at once, else the newest waiting one, else in turn.
	VkPresentModeKHR PresentMode = VK_PRESENT_MODE_FIFO_KHR;
	if( !bVSync )
	{
		uint32_t NumModes = 0;
		Vk.GetPhysicalDeviceSurfacePresentModesKHR(PhysicalDevice,State.Surface,&NumModes,NULL);
		TArray<VkPresentModeKHR> Modes;
		Modes.Add(NumModes);
		Vk.GetPhysicalDeviceSurfacePresentModesKHR(PhysicalDevice,State.Surface,&NumModes,NumModes ? &Modes(0) : NULL);
		if( Modes.FindItemIndex(VK_PRESENT_MODE_IMMEDIATE_KHR) != INDEX_NONE )
		{
			PresentMode = VK_PRESENT_MODE_IMMEDIATE_KHR;
		}
		else if( Modes.FindItemIndex(VK_PRESENT_MODE_MAILBOX_KHR) != INDEX_NONE )
		{
			PresentMode = VK_PRESENT_MODE_MAILBOX_KHR;
		}
	}

	VkSwapchainCreateInfoKHR Info;
	appMemzero(&Info,sizeof(Info));
	Info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
	Info.surface = State.Surface;
	Info.minImageCount = Max<uint32_t>(Capabilities.minImageCount + 1,3);
	if( Capabilities.maxImageCount )
	{
		Info.minImageCount = Min(Info.minImageCount,Capabilities.maxImageCount);
	}
	Info.imageFormat = SurfaceFormat.format;
	Info.imageColorSpace = SurfaceFormat.colorSpace;
	Info.imageExtent = Extent;
	Info.imageArrayLayers = 1;
	Info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	Info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	Info.preTransform = Capabilities.currentTransform;
	Info.compositeAlpha =
		(Capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR :
		(Capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR) ? VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR :
		(Capabilities.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) ? VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR :
		VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR;
	Info.presentMode = PresentMode;
	Info.clipped = VK_TRUE;
	Info.oldSwapchain = State.Swapchain;
	VkSwapchainKHR NewSwapchain = VK_NULL_HANDLE;
	const VkResult Result = Vk.CreateSwapchainKHR(Device,&Info,NULL,&NewSwapchain);
	if( State.Swapchain )
	{
		Vk.DestroySwapchainKHR(Device,State.Swapchain,NULL);
		State.Swapchain = VK_NULL_HANDLE;
	}
	if( Result != VK_SUCCESS )
	{
		static INT NumWarnings = 0;
		if( NumWarnings++ < 4 )
		{
			debugf(NAME_Warning,TEXT("HDR: no Vulkan swap chain of %ux%u (%s)"),Extent.width,Extent.height,VulkanResultText(Result));
		}
		return FALSE;
	}
	State.Swapchain = NewSwapchain;
	State.Extent = Extent;
	State.bVSync = bVSync;
	State.bStale = FALSE;
	State.MetadataMaxBrightness = 0.0f;
	uint32_t NumImages = 0;
	Vk.GetSwapchainImagesKHR(Device,State.Swapchain,&NumImages,NULL);
	State.Images.Empty();
	State.Images.Add(NumImages);
	Vk.GetSwapchainImagesKHR(Device,State.Swapchain,&NumImages,&State.Images(0));

	// The buffer the frame's pixels are read into.
	GLenum InternalFormat, Format, Type;
	INT BytesPerPixel = 4;
	GetImageFormat(InternalFormat,Format,Type,BytesPerPixel);
	const VkDeviceSize NeededSize = (VkDeviceSize)Extent.width * Extent.height * BytesPerPixel;
	if( NeededSize > State.BufferSize )
	{
		if( State.Buffer )
		{
			Vk.UnmapMemory(Device,State.BufferMemory);
			Vk.DestroyBuffer(Device,State.Buffer,NULL);
			Vk.FreeMemory(Device,State.BufferMemory,NULL);
			State.Buffer = VK_NULL_HANDLE;
			State.BufferSize = 0;
		}
		VkBufferCreateInfo BufferInfo;
		appMemzero(&BufferInfo,sizeof(BufferInfo));
		BufferInfo.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		BufferInfo.size = NeededSize;
		BufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
		BufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		if( Vk.CreateBuffer(Device,&BufferInfo,NULL,&State.Buffer) != VK_SUCCESS )
		{
			State.Buffer = VK_NULL_HANDLE;
			return FALSE;
		}
		VkMemoryRequirements Requirements;
		Vk.GetBufferMemoryRequirements(Device,State.Buffer,&Requirements);
		VkPhysicalDeviceMemoryProperties MemoryProperties;
		Vk.GetPhysicalDeviceMemoryProperties(PhysicalDevice,&MemoryProperties);
		const VkMemoryPropertyFlags Wanted = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
		INT MemoryType = INDEX_NONE;
		for( INT Index = 0; Index < (INT)MemoryProperties.memoryTypeCount && MemoryType == INDEX_NONE; Index++ )
		{
			if( (Requirements.memoryTypeBits & (1u << Index)) && (MemoryProperties.memoryTypes[Index].propertyFlags & Wanted) == Wanted )
			{
				MemoryType = Index;
			}
		}
		VkMemoryAllocateInfo MemoryInfo;
		appMemzero(&MemoryInfo,sizeof(MemoryInfo));
		MemoryInfo.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
		MemoryInfo.allocationSize = Requirements.size;
		MemoryInfo.memoryTypeIndex = MemoryType;
		if( MemoryType == INDEX_NONE
			|| Vk.AllocateMemory(Device,&MemoryInfo,NULL,&State.BufferMemory) != VK_SUCCESS
			|| Vk.BindBufferMemory(Device,State.Buffer,State.BufferMemory,0) != VK_SUCCESS
			|| Vk.MapMemory(Device,State.BufferMemory,0,VK_WHOLE_SIZE,0,&State.BufferPixels) != VK_SUCCESS )
		{
			debugf(NAME_Warning,TEXT("HDR: no Vulkan memory for the frame's pixels"));
			Vk.DestroyBuffer(Device,State.Buffer,NULL);
			State.Buffer = VK_NULL_HANDLE;
			return FALSE;
		}
		State.BufferSize = NeededSize;
	}
	debugf(TEXT("HDR: Vulkan swap chain of %ux%u, %i images, %s"),Extent.width,Extent.height,State.Images.Num(),
		PresentMode == VK_PRESENT_MODE_FIFO_KHR ? TEXT("in step with the display") : PresentMode == VK_PRESENT_MODE_IMMEDIATE_KHR ? TEXT("shown at once") : TEXT("the newest frame shown"));
	return TRUE;
}

UBOOL FVulkanHDRPresenter::BeginFrame(SDL_Window* Window,UBOOL bVSync,INT& OutSizeX,INT& OutSizeY)
{
	INT Index = FindWindowState(Window);
	if( Index == INDEX_NONE )
	{
		FWindowState State;
		State.Window = Window;
		VkBool32 bShows = VK_FALSE;
		if( !SDL_Vulkan_CreateSurface(Window,Instance,&State.Surface)
			|| Vk.GetPhysicalDeviceSurfaceSupportKHR(PhysicalDevice,QueueFamily,State.Surface,&bShows) != VK_SUCCESS || !bShows )
		{
			static UBOOL bTold = FALSE;
			if( !bTold )
			{
				bTold = TRUE;
				debugf(NAME_Warning,TEXT("HDR: no Vulkan surface for the game's window (%s): nothing is shown"),UTF8_TO_TCHAR(SDL_GetError()));
			}
			return FALSE;
		}
		VkSemaphoreCreateInfo SemaphoreInfo;
		appMemzero(&SemaphoreInfo,sizeof(SemaphoreInfo));
		SemaphoreInfo.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
		VkFenceCreateInfo FenceInfo;
		appMemzero(&FenceInfo,sizeof(FenceInfo));
		FenceInfo.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
		Vk.CreateSemaphore(Device,&SemaphoreInfo,NULL,&State.AcquireSemaphore);
		Vk.CreateSemaphore(Device,&SemaphoreInfo,NULL,&State.SubmitSemaphore);
		Vk.CreateFence(Device,&FenceInfo,NULL,&State.Fence);
		Index = Windows.AddItem(State);
	}
	FWindowState& State = Windows(Index);

	// The swap chain follows the window's size and the vertical sync setting.
	INT DrawableSizeX = 0, DrawableSizeY = 0;
	SDL_Vulkan_GetDrawableSize(Window,&DrawableSizeX,&DrawableSizeY);
	if( DrawableSizeX <= 0 || DrawableSizeY <= 0 )
	{
		return FALSE;
	}
	if( !State.Swapchain || State.bStale || State.bVSync != bVSync
		|| State.DrawableSizeX != DrawableSizeX || State.DrawableSizeY != DrawableSizeY )
	{
		if( !CreateSwapchain(State,bVSync) )
		{
			return FALSE;
		}
		State.DrawableSizeX = DrawableSizeX;
		State.DrawableSizeY = DrawableSizeY;
	}
	WaitForFrame(State);
	SetMetadata(State);
	OutSizeX = State.Extent.width;
	OutSizeY = State.Extent.height;
	return TRUE;
}

void* FVulkanHDRPresenter::GetPixelBuffer(SDL_Window* Window)
{
	const INT Index = FindWindowState(Window);
	return Index != INDEX_NONE ? Windows(Index).BufferPixels : NULL;
}

void FVulkanHDRPresenter::EndFrame(SDL_Window* Window)
{
	const INT Index = FindWindowState(Window);
	if( Index == INDEX_NONE || !Windows(Index).Swapchain )
	{
		return;
	}
	FWindowState& State = Windows(Index);

	// A swap chain image, without waiting for one for ever (a window nobody sees gets none).
	uint32_t ImageIndex = 0;
	VkResult Result = Vk.AcquireNextImageKHR(Device,State.Swapchain,200 * 1000 * 1000,State.AcquireSemaphore,VK_NULL_HANDLE,&ImageIndex);
	if( Result == VK_ERROR_OUT_OF_DATE_KHR )
	{
		State.bStale = TRUE;
		return;
	}
	if( Result != VK_SUCCESS && Result != VK_SUBOPTIMAL_KHR )
	{
		return;
	}
	if( Result == VK_SUBOPTIMAL_KHR )
	{
		State.bStale = TRUE;
	}

	// The pixels into the image, and the image made ready to show.
	VkCommandBufferBeginInfo BeginInfo;
	appMemzero(&BeginInfo,sizeof(BeginInfo));
	BeginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	BeginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	Vk.ResetCommandBuffer(CommandBuffer,0);
	Vk.BeginCommandBuffer(CommandBuffer,&BeginInfo);

	VkImageMemoryBarrier Barrier;
	appMemzero(&Barrier,sizeof(Barrier));
	Barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
	Barrier.srcQueueFamilyIndex = Barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	Barrier.image = State.Images(ImageIndex);
	Barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	Barrier.subresourceRange.levelCount = 1;
	Barrier.subresourceRange.layerCount = 1;
	Barrier.srcAccessMask = 0;
	Barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	Barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	Barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	Vk.CmdPipelineBarrier(CommandBuffer,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,NULL,0,NULL,1,&Barrier);

	VkBufferImageCopy Region;
	appMemzero(&Region,sizeof(Region));
	Region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	Region.imageSubresource.layerCount = 1;
	Region.imageExtent.width = State.Extent.width;
	Region.imageExtent.height = State.Extent.height;
	Region.imageExtent.depth = 1;
	Vk.CmdCopyBufferToImage(CommandBuffer,State.Buffer,State.Images(ImageIndex),VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&Region);

	Barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
	Barrier.dstAccessMask = 0;
	Barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
	Barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	Vk.CmdPipelineBarrier(CommandBuffer,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,0,0,NULL,0,NULL,1,&Barrier);
	Vk.EndCommandBuffer(CommandBuffer);

	const VkPipelineStageFlags WaitStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkSubmitInfo SubmitInfo;
	appMemzero(&SubmitInfo,sizeof(SubmitInfo));
	SubmitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
	SubmitInfo.waitSemaphoreCount = 1;
	SubmitInfo.pWaitSemaphores = &State.AcquireSemaphore;
	SubmitInfo.pWaitDstStageMask = &WaitStage;
	SubmitInfo.commandBufferCount = 1;
	SubmitInfo.pCommandBuffers = &CommandBuffer;
	SubmitInfo.signalSemaphoreCount = 1;
	SubmitInfo.pSignalSemaphores = &State.SubmitSemaphore;
	if( Vk.QueueSubmit(Queue,1,&SubmitInfo,State.Fence) != VK_SUCCESS )
	{
		State.bStale = TRUE;
		return;
	}
	State.bSubmitted = TRUE;

	VkPresentInfoKHR PresentInfo;
	appMemzero(&PresentInfo,sizeof(PresentInfo));
	PresentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	PresentInfo.waitSemaphoreCount = 1;
	PresentInfo.pWaitSemaphores = &State.SubmitSemaphore;
	PresentInfo.swapchainCount = 1;
	PresentInfo.pSwapchains = &State.Swapchain;
	PresentInfo.pImageIndices = &ImageIndex;
	Result = Vk.QueuePresentKHR(Queue,&PresentInfo);
	if( Result == VK_ERROR_OUT_OF_DATE_KHR || Result == VK_SUBOPTIMAL_KHR )
	{
		State.bStale = TRUE;
	}
}

void FVulkanHDRPresenter::DestroyWindowState(INT Index)
{
	FWindowState& State = Windows(Index);
	WaitForFrame(State);
	Vk.DeviceWaitIdle(Device);
	if( State.Swapchain )
	{
		Vk.DestroySwapchainKHR(Device,State.Swapchain,NULL);
	}
	if( State.Buffer )
	{
		Vk.UnmapMemory(Device,State.BufferMemory);
		Vk.DestroyBuffer(Device,State.Buffer,NULL);
		Vk.FreeMemory(Device,State.BufferMemory,NULL);
	}
	Vk.DestroySemaphore(Device,State.AcquireSemaphore,NULL);
	Vk.DestroySemaphore(Device,State.SubmitSemaphore,NULL);
	Vk.DestroyFence(Device,State.Fence,NULL);
	if( State.Surface )
	{
		Vk.DestroySurfaceKHR(Instance,State.Surface,NULL);
	}
	Windows.Remove(Index);
}

void FVulkanHDRPresenter::OnWindowClosing(SDL_Window* Window)
{
	const INT Index = FindWindowState(Window);
	if( Index != INDEX_NONE )
	{
		DestroyWindowState(Index);
	}
}

FOpenGLHDRPresenter* OpenGLCreateVulkanHDRPresenter(INT WantedOutput,FString& OutReason)
{
	FVulkanHDRPresenter* Presenter = new FVulkanHDRPresenter;
	if( !Presenter->Init(WantedOutput,OutReason) )
	{
		delete Presenter;
		return NULL;
	}
	return Presenter;
}

#endif // UT3_WITH_HDR && UT3_WITH_VULKAN_PRESENT && !PLATFORM_WEB
