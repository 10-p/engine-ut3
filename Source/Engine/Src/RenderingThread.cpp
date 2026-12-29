/*=============================================================================
	RenderingThread.cpp: Rendering thread implementation.
	Copyright 1998-2008 Epic Games, Inc. All Rights Reserved.
=============================================================================*/

#include "EnginePrivate.h"
#include "ScenePrivate.h"

/** The size of the rendering command buffer, in bytes. */
#define RENDERING_COMMAND_BUFFER_SIZE	(256*1024)

/** comment in this line to display the average amount of data per second processed by the command buffer */
//#define RENDERING_COMMAND_BUFFER_STATS	1

/** The rendering command queue. */
FRingBuffer GRenderCommandBuffer(RENDERING_COMMAND_BUFFER_SIZE, 16);

/**
 * Whether the renderer is running in a separate thread.
 * If this is false, then all rendering commands will be executed immediately instead of being enqueued in the rendering command buffer.
 */
UBOOL GIsThreadedRendering = FALSE;

/**
 * Whether the rendering thread should be created or not.
 * Currently set by command line parameter and by the ToggleRenderingThread console command.
 */
UBOOL GUseThreadedRendering = FALSE;

/** If the rendering thread has been terminated by an unhandled exception, this contains the error message. */
FString GRenderingThreadError;

UBOOL GIsRenderingThreadHealthy = TRUE;

UBOOL GGameThreadWantsToSuspendRendering = FALSE;

/**
 * If the rendering thread is in its idle loop (which ticks rendering tickables
 */
UBOOL GIsRenderingThreadIdling = FALSE;

volatile INT GRenderingThreadSleeps = 0;
/** What the rendering thread sleeps on for commands, and the game thread for a fence to be passed. */
static FEvent* GRenderCommandsEvent = NULL;
static FEvent* GRenderFenceEvent = NULL;
static volatile INT GGameThreadSleepsForFence = 0;

void RenderingThreadWake()
{
	if( GRenderCommandsEvent )
	{
		GRenderCommandsEvent->Trigger();
	}
}

/**
 * Maximum rate the rendering thread will tick tickables when idle (in Hz)
 */
FLOAT GRenderingThreadMaxIdleTickFrequency = 40.f;


/** Constructor that flushes and suspends the renderthread */
FSuspendRenderingThread::FSuspendRenderingThread()
{
	bUseRenderingThread = GUseThreadedRendering;
	bWasRenderingThreadRunning = GIsThreadedRendering;
	GUseThreadedRendering = FALSE;
	StopRenderingThread();
}

/** Destructor that starts the renderthread again */
FSuspendRenderingThread::~FSuspendRenderingThread()
{
	GUseThreadedRendering = bUseRenderingThread;
	if ( bUseRenderingThread && bWasRenderingThreadRunning )
	{
		StartRenderingThread();
	}
}


/**
 * Tick all rendering thread tickable objects
 */
void TickRenderingTickables()
{
	static DOUBLE LastTickTime = appSeconds();

	// calc how long has passed since last tick
	DOUBLE CurTime = appSeconds();
	FLOAT DeltaSeconds = CurTime - LastTickTime;
	
	// don't let idle ticks happen too fast
	UBOOL bShouldDoTick = !GIsRenderingThreadIdling || DeltaSeconds > (1.f/GRenderingThreadMaxIdleTickFrequency);

	if (!bShouldDoTick)
	{
		return;
	}

	UINT ObjectsThatResumedRendering = 0;

	// tick any rendering thread tickables
	for (INT ObjectIndex = 0; ObjectIndex < FTickableObject::RenderingThreadTickableObjects.Num(); ObjectIndex++)
	{
		FTickableObject* TickableObject = FTickableObject::RenderingThreadTickableObjects(ObjectIndex);
		// make sure it wants to be ticked
		if (TickableObject->IsTickable())
		{
			if (GGameThreadWantsToSuspendRendering && TickableObject->NeedsRenderingResumedForRenderingThreadTick())
			{
				RHIResumeRendering();
				ObjectsThatResumedRendering++;
			}
			TickableObject->Tick(DeltaSeconds);
		}
	}
	// update the last time we ticked
	LastTickTime = CurTime;

	// if no ticked objects resumed rendering, make sure we're suspended if game thread wants us to be
	if (ObjectsThatResumedRendering == 0 && GGameThreadWantsToSuspendRendering)
	{
		RHISuspendRendering();
	}
}

/** Accumulates how many cycles the renderthread has been idle. It's defined in RenderingThread.cpp. */
DWORD GRenderThreadIdle = 0;
/** How many cycles the renderthread used (excluding idle time). It's set once per frame in FViewport::Draw. */
DWORD GRenderThreadTime = 0;

/** The rendering thread main loop */
void RenderingThreadMain()
{
#if RENDERING_COMMAND_BUFFER_STATS
	static UINT		RenderingCommandByteCount = 0;
	static DOUBLE	Then = 0.0;
#endif

	volatile void* ReadPointer = NULL;
	UINT NumReadBytes = 0;
	ReadPointer = GRenderCommandBuffer.BeginRead(ReadPointer,NumReadBytes) ? ReadPointer : NULL;

	while(GIsThreadedRendering)
	{
		// Command processing loop.
		while ( ReadPointer )
		{
			SCOPE_CYCLE_COUNTER(STAT_RenderingBusyTime);
			FRenderCommand* Command = (FRenderCommand*)ReadPointer;
			UINT CommandSize = Command->Execute();
			Command->~FRenderCommand();
			GRenderCommandBuffer.FinishRead(CommandSize);
#if RENDERING_COMMAND_BUFFER_STATS
			RenderingCommandByteCount += CommandSize;
#endif
			ReadPointer = GRenderCommandBuffer.BeginRead(ReadPointer,NumReadBytes) ? ReadPointer : NULL;
		}

		// Idle loop:
		{
			SCOPE_CYCLE_COUNTER(STAT_RenderingIdleTime);
			GIsRenderingThreadIdling = TRUE;
			DWORD IdleStart = appCycles();
			while ( GIsThreadedRendering && !GRenderCommandBuffer.BeginRead(ReadPointer,NumReadBytes) )
			{
				if (GHandleDirtyDiscError)
				{
					appHandleIOFailure( NULL );
				}

#if ALLOW_TRACEDUMP
				// Suspend rendering thread while we're trace dumping to avoid running out of memory due to holding
				// an IRQ for too long.
				extern UBOOL GShouldTraceGameTick;
				while( GShouldTraceGameTick )
				{
					appSleep( 1 );
				}
#endif

				// Sleep until a command is written. The flag is set, then the buffer asked a few more times (a
				// command written while the flag went up is seen so), then the thread sleeps: a millisecond at
				// most, for what is ticked below.
				if( GRenderCommandsEvent )
				{
					appInterlockedExchange((INT*)&GRenderingThreadSleeps,1);
					UBOOL bHasCommands = FALSE;
					for( INT Try=0; Try<64 && !bHasCommands; Try++ )
					{
						bHasCommands = GRenderCommandBuffer.BeginRead(ReadPointer,NumReadBytes);
					}
					if( !bHasCommands )
					{
						GRenderCommandsEvent->Wait(1);
					}
					appInterlockedExchange((INT*)&GRenderingThreadSleeps,0);
				}
				else
				{
					appSleep(0);
				}

				GRenderThreadIdle += appCycles() - IdleStart;
				// tick tickable objects when there are no commands to process, so if there are
				// no commands for a long time, we don't want to starve the tickables
				TickRenderingTickables();
				IdleStart = appCycles();

#if RENDERING_COMMAND_BUFFER_STATS
				DOUBLE Now = appSeconds();
				if( Now - Then > 2.0 )
				{
					debugf( TEXT( "RenderCommands: %7d bytes per second" ), UINT( RenderingCommandByteCount / ( Now - Then ) ) );
					Then = Now;
					RenderingCommandByteCount = 0;
				}
#endif
			}
			GIsRenderingThreadIdling = FALSE;
			GRenderThreadIdle += appCycles() - IdleStart;
		}
	};

	// Advance and reset the rendering thread stats before returning from the thread.
	// This is necessary to prevent the stats for the last frame of the thread from persisting.
	STAT(GStatManager.AdvanceFrameForThread());
}

/**
 * Set by a renderer whose device belongs to one thread at a time (an OpenGL context): called on the thread that
 * takes over rendering, and on the thread that gives it up.
 */
void (*GRHIAcquireThreadOwnership)() = NULL;
void (*GRHIReleaseThreadOwnership)() = NULL;

/**
 * Set by a renderer that draws through the window system's library: called when the client is about to close that
 * library, with the rendering thread stopped. What is destroyed later (the globals' resources) must not use it.
 */
void (*GRHIWindowSystemClosing)() = NULL;

/** The rendering thread runnable object. */
class FRenderingThread : public FRunnable
{
public:

	// FRunnable interface.
	virtual UBOOL Init(void) 
	{ 
		FLightPrimitiveInteraction::InitializeMemoryPool();
		return TRUE; 
	}
	virtual void Exit(void) {}
	virtual void Stop(void) {}
	virtual DWORD Run(void)
	{
		if( GRHIAcquireThreadOwnership )
		{
			GRHIAcquireThreadOwnership();
		}
#if _MSC_VER && !XBOX
		extern INT CreateMiniDump( LPEXCEPTION_POINTERS ExceptionInfo );
		if(!appIsDebuggerPresent())
		{
			__try
			{
				RenderingThreadMain();
			}
			__except( CreateMiniDump( GetExceptionInformation() ) )
			{
				GRenderingThreadError = GErrorHist;

				// Use a memory barrier to ensure that the game thread sees the write to GRenderingThreadError before
				// the write to GIsRenderingThreadHealthy.
				appMemoryBarrier();

				GIsRenderingThreadHealthy = FALSE;
			}
		}
		else
#endif
		{
			RenderingThreadMain();
		}

		if( GRHIReleaseThreadOwnership )
		{
			GRHIReleaseThreadOwnership();
		}
		return 0;
	}
};

/** Thread used for rendering */
FRunnableThread* GRenderingThread = NULL;
FRunnable* GRenderingThreadRunnable = NULL;

void StartRenderingThread()
{
	check(!GIsThreadedRendering && GUseThreadedRendering);

	// Turn on the threaded rendering flag.
	GIsThreadedRendering = TRUE;

	// the rendering thread takes the device over
	if( GRHIReleaseThreadOwnership )
	{
		GRHIReleaseThreadOwnership();
	}

	// The events the rendering thread and the game thread sleep on for each other (-renderpoll: they ask again
	// and again instead, as they used to).
	if( !GRenderCommandsEvent && !ParseParam(appCmdLine(),TEXT("renderpoll")) )
	{
		GRenderCommandsEvent = GSynchronizeFactory->CreateSynchEvent(FALSE);
		GRenderFenceEvent = GSynchronizeFactory->CreateSynchEvent(FALSE);
	}

	// Create the rendering thread.
	GRenderingThreadRunnable = new FRenderingThread();

	EThreadPriority RenderingThreadPrio = TPri_Normal;
#if PS3
	// below normal, so streaming doesn't get blocked
	RenderingThreadPrio = TPri_BelowNormal;
#endif
	GRenderingThread = GThreadFactory->CreateThread(GRenderingThreadRunnable, TEXT("RenderingThread"), 0, 0, 0, RenderingThreadPrio);

#if XBOX
	if( GIsRHIInitialized )
	{
		// transfer ownership of D3D device to rendering thread
#if USE_XeD3D_RHI
		extern IDirect3DDevice9* GDirect3DDevice;
		// transfer ownership of D3D device to main thread		
		DWORD RenderingThreadID = GRenderingThread->GetThreadID();
		GDirect3DDevice->SetThreadOwnership(RenderingThreadID);        
#endif // USE_XeD3D_RHI
	}
	// Assign the rendering thread to the specified hwthread
	GRenderingThread->SetProcessorAffinity(RENDERING_HWTHREAD);
#endif
	
}

void StopRenderingThread()
{
	if(GIsThreadedRendering)
	{
		// Get the list of objects which need to be cleaned up when the rendering thread is done with them.
		FPendingCleanupObjects* PendingCleanupObjects = GetPendingCleanupObjects();

#if XBOX && USE_XeD3D_RHI
		if( GIsRHIInitialized )
		{
			// transfer ownership of D3D device to main thread
			DWORD GameThreadID = appGetCurrentThreadId();
			ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
				TransferRenderThreadOwnership,
				DWORD,GameThreadID,GameThreadID,
			{
				// release ownership of D3D device from rendering thread
				extern IDirect3DDevice9* GDirect3DDevice;			
				GDirect3DDevice->SetThreadOwnership(GameThreadID);
			});
		}
#endif
		// Make sure we're not in the middle of streaming textures.
		(*GFlushStreamingFunc)();

		// Wait for the rendering thread to finish executing all enqueued commands.
		FlushRenderingCommands();

		// Turn off the threaded rendering flag.
		GIsThreadedRendering = FALSE;

		// Wait for the rendering thread to return.
		GRenderingThread->WaitForCompletion();

		// the device is this thread's again
		if( GRHIAcquireThreadOwnership )
		{
			GRHIAcquireThreadOwnership();
		}

		// Destroy the rendering thread objects.
		GThreadFactory->Destroy(GRenderingThread);
		GRenderingThread = NULL;
		delete GRenderingThreadRunnable;
		GRenderingThreadRunnable = NULL;

		// Delete the pending cleanup objects which were in use by the rendering thread.
		delete PendingCleanupObjects;

		FDynamicMeshEmitterData::FInstanceBufferDesc::EmptyGarbage();
	}
}

void CheckRenderingThreadHealth()
{
	if(!GIsRenderingThreadHealthy)
	{
		GErrorHist[0] = 0;
		GIsCriticalError = FALSE;
		GError->Logf(TEXT("Rendering thread exception:\r\n%s"),*GRenderingThreadError);
	}
	
	GLog->FlushThreadedLogs();

	// Process pending windows messages, which is necessary to the rendering thread in some rare cases where DX10
	// sends window messages (from IDXGISwapChain::Present) to the main thread owned viewport window.
	// Only process sent messages to minimize the opportunity for re-entry in the editor, since wx messages are not deferred.
	#if _WINDOWS
		appWinPumpSentMessages();
	#endif
}

UBOOL IsInRenderingThread()
{
	return !GRenderingThread || (appGetCurrentThreadId() == GRenderingThread->GetThreadID());
}

UBOOL IsInGameThread()
{
	// if the game thread is uninitialized, then we are calling this VERY early before other threads will have started up, so it will be the game thread
	return !GIsGameThreadIdInitialized || appGetCurrentThreadId() == GGameThreadId;
}

void FRenderCommandFence::BeginFence()
{
	appInterlockedIncrement((INT*)&NumPendingFences);

	ENQUEUE_UNIQUE_RENDER_COMMAND_ONEPARAMETER(
		FenceCommand,
		FRenderCommandFence*,Fence,this,
		{
			// Use a memory barrier to ensure that memory writes made by the rendering thread are visible to the game thread before the
			// NumPendingFences decrement.
			appMemoryBarrier();

			appInterlockedDecrement((INT*)&Fence->NumPendingFences);
			// (the game thread may be asleep waiting for this)
			if( GGameThreadSleepsForFence && GRenderFenceEvent )
			{
				GRenderFenceEvent->Trigger();
			}
		});
}

UINT FRenderCommandFence::GetNumPendingFences() const
{
	CheckRenderingThreadHealth();
	return NumPendingFences;
}

/** Accumulates how many cycles the gamethread has been idle. */
DWORD GGameThreadIdle = 0;
/** How many cycles the gamethread used (excluding idle time). It's set once per frame in FViewport::Draw. */
DWORD GGameThreadTime = 0;

/**
 * Waits for pending fence commands to retire.
 * @param NumFencesLeft	- Maximum number of fence commands to leave in queue
 */
void FRenderCommandFence::Wait( UINT NumFencesLeft/*=0*/ ) const
{
	check(IsInGameThread());

	SCOPE_CYCLE_COUNTER(STAT_GameIdleTime);
	DWORD IdleStart = appCycles();
	while(NumPendingFences > NumFencesLeft)
	{
		// Check that the rendering thread is still running.
		CheckRenderingThreadHealth();

		// Sleep until the rendering thread passes a fence (a millisecond at most: its health is looked at above).
		if( GRenderFenceEvent )
		{
			appInterlockedExchange((INT*)&GGameThreadSleepsForFence,1);
			if( NumPendingFences > NumFencesLeft )
			{
				GRenderFenceEvent->Wait(1);
			}
			appInterlockedExchange((INT*)&GGameThreadSleepsForFence,0);
		}
		else
		{
			appSleep(0);
		}
	};
	GGameThreadIdle += appCycles() - IdleStart;
}

/**
 * Waits for all deferred deleted objects to be cleaned up. Should only be used from the game thread.
 */
void FlushDeferredDeletion()
{
#if XBOX && USE_XeD3D_RHI
	// make sure all textures are freed up after GCing
	FlushRenderingCommands();
	extern void DeleteUnusedXeResources();
	ENQUEUE_UNIQUE_RENDER_COMMAND( BlockUntilGPUIdle, { XeBlockUntilGPUIdle(); } );
	for( INT i=0; i<2; i++ )
	{
		ENQUEUE_UNIQUE_RENDER_COMMAND( DeleteResources, { DeleteUnusedXeResources(); } );
	}
	FlushRenderingCommands();
#elif PS3 && USE_PS3_RHI
	// make sure all textures are freed up after GCing
	FlushRenderingCommands();
	extern void DeleteUnusedPS3Resources();
	ENQUEUE_UNIQUE_RENDER_COMMAND( BlockUntilGPUIdle, { GPS3Gcm->BlockUntilGPUIdle(); } );
	for( INT i=0; i<2; i++ )
	{
		ENQUEUE_UNIQUE_RENDER_COMMAND( DeleteResources, { DeleteUnusedPS3Resources(); } );
	}
	FlushRenderingCommands();
#endif
}

/**
 * Waits for the rendering thread to finish executing all pending rendering commands.  Should only be used from the game thread.
 */
void FlushRenderingCommands()
{
	// Find the objects which may be cleaned up once the rendering thread command queue has been flushed.
	FPendingCleanupObjects* PendingCleanupObjects = GetPendingCleanupObjects();

	// Issue a fence command to the rendering thread and wait for it to complete.
	FRenderCommandFence Fence;
	Fence.BeginFence();
	Fence.Wait();

	// Delete the objects which were enqueued for deferred cleanup before the command queue flush.
	delete PendingCleanupObjects;
}

/** The set of deferred cleanup objects which are pending cleanup. */
FPendingCleanupObjects* GPendingCleanupObjects = NULL;

FPendingCleanupObjects::~FPendingCleanupObjects()
{
	for(INT ObjectIndex = 0;ObjectIndex < Num();ObjectIndex++)
	{
		(*this)(ObjectIndex)->FinishCleanup();
	}
}

void BeginCleanup(FDeferredCleanupInterface* CleanupObject)
{
	if(GIsThreadedRendering)
	{
		// If no pending cleanup set exists, create a new one.
		if(!GPendingCleanupObjects)
		{
			GPendingCleanupObjects = new FPendingCleanupObjects();
		}

		// Add the specified object to the pending cleanup set.
		GPendingCleanupObjects->AddItem(CleanupObject);
	}
	else
	{
		CleanupObject->FinishCleanup();
	}
}

FPendingCleanupObjects* GetPendingCleanupObjects()
{
	FPendingCleanupObjects* OldPendingCleanupObjects = GPendingCleanupObjects;
	GPendingCleanupObjects = NULL;

	return OldPendingCleanupObjects;
}
