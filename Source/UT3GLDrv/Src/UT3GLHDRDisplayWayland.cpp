/*=============================================================================
	UT3GLHDRDisplayWayland.cpp: whether a Linux desktop shows HDR (UT3HDR.h, HDRDisplaySupport).

	HDR leaves a Linux desktop only through a Wayland compositor's colour management (wp_color_manager_v1): an X11
	session has none. The compositor is asked how each of its outputs is set up (wp_color_management_output_v1, its
	image description): an output in HDR mode is described with the PQ or HLG transfer function. (A peak above the
	reference white is no sign of it: KDE gives an SDR display with its brightness turned down that headroom too.)
	The game itself may run on XWayland: the compositor is the one WAYLAND_DISPLAY names.

	libwayland-client is opened at run time; the engine links none of it. The protocol's interfaces are written out
	here from color-management-v1.xml (wayland-protocols, staging), version 1, for the few messages this sends.
=============================================================================*/

#include "UT3GLDrvPrivate.h"

#if UT3_WITH_HDR && PLATFORM_LINUX && !PLATFORM_ANDROID

#include <dlfcn.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "UT3GLHDRDisplay.h"

namespace
{

/** libwayland-client's own types, as its headers declare them (wayland-util.h). */
struct wl_message
{
	const char*					name;
	const char*					signature;
	const struct wl_interface**	types;
};
struct wl_interface
{
	const char*					name;
	int							version;
	int							method_count;
	const struct wl_message*	methods;
	int							event_count;
	const struct wl_message*	events;
};
struct wl_proxy;
struct wl_display;

/** The library's functions this uses. */
struct FWaylandClient
{
	void* Library;
	struct wl_display* (*display_connect)( const char* );
	void (*display_disconnect)( struct wl_display* );
	int (*display_roundtrip)( struct wl_display* );
	struct wl_proxy* (*proxy_marshal_flags)( struct wl_proxy*, uint32_t, const struct wl_interface*, uint32_t, uint32_t, ... );
	int (*proxy_add_listener)( struct wl_proxy*, void (**)(void), void* );
	void (*proxy_destroy)( struct wl_proxy* );
	uint32_t (*proxy_get_version)( struct wl_proxy* );
	const struct wl_interface* registry_interface;
	const struct wl_interface* output_interface;
};

/** color-management-v1.xml's enums. */
enum { TF_EXT_LINEAR = 5, TF_ST2084_PQ = 11, TF_HLG = 13 };
const char* TransferFunctionNames[15] =
{
	"none", "BT.1886", "gamma 2.2", "gamma 2.8", "ST 240", "linear", "log 100", "log 316", "xvYCC", "sRGB",
	"extended sRGB", "PQ", "ST 428", "HLG", "power 2.4"
};
enum { FEATURE_PARAMETRIC = 1 };

extern const struct wl_interface ManagerInterface, ManagerOutputInterface, ImageDescriptionInterface, ImageInfoInterface;

/** (the wl_output entry is filled in when the library is open: it is the library's) */
const struct wl_interface* GetOutputTypes[2] = { &ManagerOutputInterface, NULL };
const struct wl_interface* NewImageDescriptionTypes[1] = { &ImageDescriptionInterface };
const struct wl_interface* NewImageInfoTypes[1] = { &ImageInfoInterface };
const struct wl_interface* NullTypes[8] = { NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL };

const struct wl_message ManagerRequests[7] =
{
	{ "destroy", "", NullTypes },
	{ "get_output", "no", GetOutputTypes },
	{ "get_surface", "no", NullTypes },
	{ "get_surface_feedback", "no", NullTypes },
	{ "create_icc_creator", "n", NullTypes },
	{ "create_parametric_creator", "n", NullTypes },
	{ "create_windows_scrgb", "n", NullTypes },
};
const struct wl_message ManagerEvents[5] =
{
	{ "supported_intent", "u", NullTypes },
	{ "supported_feature", "u", NullTypes },
	{ "supported_tf_named", "u", NullTypes },
	{ "supported_primaries_named", "u", NullTypes },
	{ "done", "", NullTypes },
};
const struct wl_interface ManagerInterface = { "wp_color_manager_v1", 1, 7, ManagerRequests, 5, ManagerEvents };

const struct wl_message ManagerOutputRequests[2] =
{
	{ "destroy", "", NullTypes },
	{ "get_image_description", "n", NewImageDescriptionTypes },
};
const struct wl_message ManagerOutputEvents[1] = { { "image_description_changed", "", NullTypes } };
const struct wl_interface ManagerOutputInterface = { "wp_color_management_output_v1", 1, 2, ManagerOutputRequests, 1, ManagerOutputEvents };

const struct wl_message ImageDescriptionRequests[2] =
{
	{ "destroy", "", NullTypes },
	{ "get_information", "n", NewImageInfoTypes },
};
const struct wl_message ImageDescriptionEvents[2] =
{
	{ "failed", "us", NullTypes },
	{ "ready", "u", NullTypes },
};
const struct wl_interface ImageDescriptionInterface = { "wp_image_description_v1", 1, 2, ImageDescriptionRequests, 2, ImageDescriptionEvents };

const struct wl_message ImageInfoEvents[11] =
{
	{ "done", "", NullTypes },
	{ "icc_file", "hu", NullTypes },
	{ "primaries", "iiiiiiii", NullTypes },
	{ "primaries_named", "u", NullTypes },
	{ "tf_power", "u", NullTypes },
	{ "tf_named", "u", NullTypes },
	{ "luminances", "uuu", NullTypes },
	{ "target_primaries", "iiiiiiii", NullTypes },
	{ "target_luminance", "uu", NullTypes },
	{ "target_max_cll", "u", NullTypes },
	{ "target_max_fall", "u", NullTypes },
};
const struct wl_interface ImageInfoInterface = { "wp_image_description_info_v1", 1, 0, NULL, 11, ImageInfoEvents };

/** What the registry and the colour manager said. */
struct FWaylandState
{
	FWaylandClient*	Client;
	struct wl_proxy* Registry;
	UINT			ManagerName;
	UINT			ManagerVersion;
	TArray<UINT>	OutputNames;
	UBOOL			bParametric;
	UBOOL			bTakesPQ;
	UBOOL			bTakesLinear;
};

/** One output's image description. */
struct FOutputState
{
	UBOOL	bReady;
	UBOOL	bFailed;
	UBOOL	bDone;
	UINT	TransferFunction;
	UINT	MaxLuminance;
	UINT	ReferenceLuminance;
	UINT	TargetMaxLuminance;
};

void OnGlobal( void* Data, struct wl_proxy*, uint32_t Name, const char* Interface, uint32_t Version )
{
	FWaylandState* State = (FWaylandState*)Data;
	if( strcmp( Interface, "wp_color_manager_v1" ) == 0 )
	{
		State->ManagerName = Name;
		State->ManagerVersion = Version;
	}
	else if( strcmp( Interface, "wl_output" ) == 0 )
	{
		State->OutputNames.AddItem( Name );
	}
}
void OnGlobalRemove( void*, struct wl_proxy*, uint32_t ) {}

void OnSupportedIntent( void*, struct wl_proxy*, uint32_t ) {}
void OnSupportedFeature( void* Data, struct wl_proxy*, uint32_t Feature )
{
	((FWaylandState*)Data)->bParametric |= Feature == FEATURE_PARAMETRIC;
}
void OnSupportedTransferFunction( void* Data, struct wl_proxy*, uint32_t TransferFunction )
{
	FWaylandState* State = (FWaylandState*)Data;
	State->bTakesPQ |= TransferFunction == TF_ST2084_PQ;
	State->bTakesLinear |= TransferFunction == TF_EXT_LINEAR;
}
void OnSupportedPrimaries( void*, struct wl_proxy*, uint32_t ) {}
void OnManagerDone( void*, struct wl_proxy* ) {}

void OnImageDescriptionFailed( void* Data, struct wl_proxy*, uint32_t, const char* )
{
	((FOutputState*)Data)->bFailed = TRUE;
}
void OnImageDescriptionReady( void* Data, struct wl_proxy*, uint32_t )
{
	((FOutputState*)Data)->bReady = TRUE;
}

void OnInfoDone( void* Data, struct wl_proxy* )
{
	((FOutputState*)Data)->bDone = TRUE;
}
void OnInfoIccFile( void*, struct wl_proxy*, int32_t File, uint32_t )
{
	close( File );
}
void OnInfoPrimaries( void*, struct wl_proxy*, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t ) {}
void OnInfoPrimariesNamed( void*, struct wl_proxy*, uint32_t ) {}
void OnInfoTargetPrimaries( void*, struct wl_proxy*, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t ) {}
void OnInfoTransferPower( void*, struct wl_proxy*, uint32_t ) {}
void OnInfoTransferNamed( void* Data, struct wl_proxy*, uint32_t TransferFunction )
{
	((FOutputState*)Data)->TransferFunction = TransferFunction;
}
void OnInfoLuminances( void* Data, struct wl_proxy*, uint32_t, uint32_t MaxLuminance, uint32_t ReferenceLuminance )
{
	((FOutputState*)Data)->MaxLuminance = MaxLuminance;
	((FOutputState*)Data)->ReferenceLuminance = ReferenceLuminance;
}
void OnInfoTargetLuminance( void* Data, struct wl_proxy*, uint32_t, uint32_t MaxLuminance )
{
	((FOutputState*)Data)->TargetMaxLuminance = MaxLuminance;
}
void OnInfoTargetMaxCll( void*, struct wl_proxy*, uint32_t ) {}
void OnInfoTargetMaxFall( void*, struct wl_proxy*, uint32_t ) {}

typedef void (*FListenerFunction)(void);

UBOOL OpenWaylandClient( FWaylandClient& Client )
{
	appMemzero( &Client, sizeof(Client) );
	Client.Library = dlopen( "libwayland-client.so.0", RTLD_NOW | RTLD_LOCAL );
	if( !Client.Library )
	{
		return FALSE;
	}
	*(void**)&Client.display_connect = dlsym( Client.Library, "wl_display_connect" );
	*(void**)&Client.display_disconnect = dlsym( Client.Library, "wl_display_disconnect" );
	*(void**)&Client.display_roundtrip = dlsym( Client.Library, "wl_display_roundtrip" );
	*(void**)&Client.proxy_marshal_flags = dlsym( Client.Library, "wl_proxy_marshal_flags" );
	*(void**)&Client.proxy_add_listener = dlsym( Client.Library, "wl_proxy_add_listener" );
	*(void**)&Client.proxy_destroy = dlsym( Client.Library, "wl_proxy_destroy" );
	*(void**)&Client.proxy_get_version = dlsym( Client.Library, "wl_proxy_get_version" );
	Client.registry_interface = (const struct wl_interface*)dlsym( Client.Library, "wl_registry_interface" );
	Client.output_interface = (const struct wl_interface*)dlsym( Client.Library, "wl_output_interface" );
	// (wl_proxy_marshal_flags came with libwayland 1.20)
	if( !Client.display_connect || !Client.display_disconnect || !Client.display_roundtrip || !Client.proxy_marshal_flags
	||	!Client.proxy_add_listener || !Client.proxy_destroy || !Client.proxy_get_version || !Client.registry_interface || !Client.output_interface )
	{
		dlclose( Client.Library );
		Client.Library = NULL;
		return FALSE;
	}
	GetOutputTypes[1] = Client.output_interface;
	return TRUE;
}

/** wl_registry.bind: the object of a global, at the version given. */
struct wl_proxy* Bind( FWaylandClient& Client, struct wl_proxy* Registry, UINT Name, const struct wl_interface* Interface, UINT Version )
{
	// (wl_registry's request 0, bind: name, then the new id's interface name and version)
	return Client.proxy_marshal_flags( Registry, 0, Interface, Version, 0, Name, Interface->name, Version, NULL );
}

} // namespace

EHDRDisplay UT3GLWaylandHDRDisplay( FString& OutWhat )
{
	const char* WaylandDisplay = getenv( "WAYLAND_DISPLAY" );
	if( !WaylandDisplay || !*WaylandDisplay )
	{
		OutWhat = TEXT("not HDR: an X11 session has no HDR window (a Wayland session with HDR on has)");
		return HDRD_No;
	}
	FWaylandClient Client;
	if( !OpenWaylandClient( Client ) )
	{
		OutWhat = TEXT("cannot tell: no libwayland-client 1.20 or newer to ask the compositor with");
		return HDRD_Unknown;
	}
	struct wl_display* Display = Client.display_connect( NULL );
	if( !Display )
	{
		dlclose( Client.Library );
		OutWhat = FString::Printf( TEXT("cannot tell: the compositor at %s does not answer"), ANSI_TO_TCHAR(WaylandDisplay) );
		return HDRD_Unknown;
	}

	FWaylandState State;
	State.Client = &Client;
	State.ManagerName = 0;
	State.ManagerVersion = 0;
	State.bParametric = State.bTakesPQ = State.bTakesLinear = FALSE;
	// (wl_display's request 1, get_registry)
	State.Registry = Client.proxy_marshal_flags( (struct wl_proxy*)Display, 1, Client.registry_interface, Client.proxy_get_version( (struct wl_proxy*)Display ), 0, NULL );
	static FListenerFunction RegistryListener[2] = { (FListenerFunction)OnGlobal, (FListenerFunction)OnGlobalRemove };
	Client.proxy_add_listener( State.Registry, RegistryListener, &State );
	Client.display_roundtrip( Display );

	EHDRDisplay Answer = HDRD_No;
	if( !State.ManagerName )
	{
		OutWhat = TEXT("not HDR: the compositor has no colour management (wp_color_manager_v1), which HDR windows need");
	}
	else
	{
		struct wl_proxy* Manager = Bind( Client, State.Registry, State.ManagerName, &ManagerInterface, 1 );
		static FListenerFunction ManagerListener[5] =
		{
			(FListenerFunction)OnSupportedIntent, (FListenerFunction)OnSupportedFeature, (FListenerFunction)OnSupportedTransferFunction,
			(FListenerFunction)OnSupportedPrimaries, (FListenerFunction)OnManagerDone
		};
		Client.proxy_add_listener( Manager, ManagerListener, &State );
		Client.display_roundtrip( Display );

		UINT HDROutputs = 0, PeakNits = 0, DesktopWhite = 0;
		FString Outputs;
		for( INT OutputIndex = 0; OutputIndex < State.OutputNames.Num(); OutputIndex++ )
		{
			struct wl_proxy* Output = Bind( Client, State.Registry, State.OutputNames(OutputIndex), Client.output_interface, 1 );
			// (wp_color_manager_v1's request 1, get_output; wp_color_management_output_v1's request 1, get_image_description)
			struct wl_proxy* ManagerOutput = Client.proxy_marshal_flags( Manager, 1, &ManagerOutputInterface, 1, 0, NULL, Output );
			struct wl_proxy* Description = Client.proxy_marshal_flags( ManagerOutput, 1, &ImageDescriptionInterface, 1, 0, NULL );
			FOutputState OutputState;
			appMemzero( &OutputState, sizeof(OutputState) );
			static FListenerFunction DescriptionListener[2] = { (FListenerFunction)OnImageDescriptionFailed, (FListenerFunction)OnImageDescriptionReady };
			Client.proxy_add_listener( Description, DescriptionListener, &OutputState );
			Client.display_roundtrip( Display );
			if( OutputState.bReady )
			{
				// (wp_image_description_v1's request 1, get_information; the information ends with its done event)
				struct wl_proxy* Info = Client.proxy_marshal_flags( Description, 1, &ImageInfoInterface, 1, 0, NULL );
				static FListenerFunction InfoListener[11] =
				{
					(FListenerFunction)OnInfoDone, (FListenerFunction)OnInfoIccFile, (FListenerFunction)OnInfoPrimaries,
					(FListenerFunction)OnInfoPrimariesNamed, (FListenerFunction)OnInfoTransferPower, (FListenerFunction)OnInfoTransferNamed,
					(FListenerFunction)OnInfoLuminances, (FListenerFunction)OnInfoTargetPrimaries, (FListenerFunction)OnInfoTargetLuminance,
					(FListenerFunction)OnInfoTargetMaxCll, (FListenerFunction)OnInfoTargetMaxFall
				};
				Client.proxy_add_listener( Info, InfoListener, &OutputState );
				Client.display_roundtrip( Display );
				Client.proxy_destroy( Info );
			}
			const UBOOL bHDR = OutputState.TransferFunction == TF_ST2084_PQ || OutputState.TransferFunction == TF_HLG;
			Outputs += FString::Printf( TEXT("%s%s, white %i, peak %i nits"), Outputs.Len() ? TEXT("; ") : TEXT(""),
				OutputState.TransferFunction < ARRAY_COUNT(TransferFunctionNames) ? ANSI_TO_TCHAR(TransferFunctionNames[OutputState.TransferFunction]) : TEXT("?"),
				OutputState.ReferenceLuminance, Max( OutputState.MaxLuminance, OutputState.TargetMaxLuminance ) );
			if( bHDR )
			{
				HDROutputs++;
				PeakNits = Max( PeakNits, OutputState.TargetMaxLuminance ? OutputState.TargetMaxLuminance : OutputState.MaxLuminance );
				// (the white the compositor shows SDR windows with: the test pattern's patch beside paper white)
				DesktopWhite = DesktopWhite ? DesktopWhite : OutputState.ReferenceLuminance;
			}
			// (the destroy requests, 0 of each)
			Client.proxy_marshal_flags( Description, 0, NULL, 1, 1 );
			Client.proxy_marshal_flags( ManagerOutput, 0, NULL, 1, 1 );
			Client.proxy_destroy( Output );
		}
		Client.proxy_marshal_flags( Manager, 0, NULL, 1, 1 );

		if( !State.bParametric || !(State.bTakesPQ || State.bTakesLinear) )
		{
			OutWhat = TEXT("not HDR: the compositor takes no PQ or linear window (its colour management has no parametric descriptions)");
		}
		else if( HDROutputs == 0 )
		{
			OutWhat = FString::Printf( TEXT("not HDR: none of the compositor's outputs is in HDR mode (%s)"), *Outputs );
		}
		else
		{
			Answer = HDRD_Yes;
			OutWhat = FString::Printf( TEXT("HDR: %i of %i outputs in HDR mode, peak %i nits as the compositor says (%s)"), HDROutputs, State.OutputNames.Num(), PeakNits, *Outputs );
		}
		GHDRDesktopWhite = Answer == HDRD_Yes ? (FLOAT)DesktopWhite : 0.0f;
	}
	Client.proxy_destroy( State.Registry );
	Client.display_disconnect( Display );
	dlclose( Client.Library );
	return Answer;
}

#endif
