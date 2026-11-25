/*=============================================================================
	android_bridge.cpp: the Android app's process set-up for the engine.

	GameActivity calls nativePrepareProcess before SDLActivity starts SDL_main, so the engine's
	first look at its environment finds its game folder: UT3_ANDROID_DATA is the folder (Binaries,
	Engine, UTGame as on a PC), UT3_ANDROID_BASEDIR its Binaries directory, the working directory is
	already there (../UTGame and ../Engine resolve as on a desktop), and $HOME is the app's private
	storage. The engine writes its logs, inis and saves under UTGame itself. JNI and POSIX only.
=============================================================================*/

#include <jni.h>
#include <android/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOG_TAG "UT3Bridge"
#define LOGI(...) __android_log_print( ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__ )
#define LOGE(...) __android_log_print( ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__ )

// mkdir -p.
static bool MakeDirs( const char* Path )
{
	char Tmp[1024];
	int Len = snprintf( Tmp, sizeof(Tmp), "%s", Path );
	if( Len <= 0 || Len >= (int)sizeof(Tmp) )
		return false;
	if( Tmp[Len-1] == '/' )
		Tmp[Len-1] = 0;
	for( char* P = Tmp + 1; *P; P++ )
		if( *P == '/' )
		{
			*P = 0;
			if( mkdir( Tmp, 0775 ) != 0 && errno != EEXIST )
				return false;
			*P = '/';
		}
	return mkdir( Tmp, 0775 ) == 0 || errno == EEXIST;
}

static bool Child( char* Out, size_t OutSize, const char* Root, const char* Name )
{
	int Len = snprintf( Out, OutSize, "%s/%s", Root, Name );
	return Len > 0 && (size_t)Len < OutSize;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_ut3_android_GameActivity_nativePrepareProcess( JNIEnv* Env, jclass, jstring DataRootString, jstring HomeDirString )
{
	if( !DataRootString || !HomeDirString )
		return JNI_FALSE;
	const char* DataRoot = Env->GetStringUTFChars( DataRootString, NULL );
	const char* HomeDir  = Env->GetStringUTFChars( HomeDirString, NULL );
	bool Ok = DataRoot && HomeDir;

	// Binaries/ is where the engine runs, as UT3.exe does on a PC; a game folder copied without it gets an empty one.
	char BinariesDir[1024];
	if( Ok && !Child( BinariesDir, sizeof(BinariesDir), DataRoot, "Binaries" ) )
		Ok = false;
	if( Ok && !MakeDirs( BinariesDir ) )
		LOGE( "could not create %s: %s", BinariesDir, strerror(errno) );
	if( Ok && !MakeDirs( HomeDir ) )
		LOGE( "could not create the home directory %s: %s", HomeDir, strerror(errno) );

	if( Ok && setenv( "HOME", HomeDir, 1 ) != 0 )
		Ok = false;
	if( Ok && setenv( "UT3_ANDROID_DATA", DataRoot, 1 ) != 0 )
		Ok = false;
	if( Ok && setenv( "UT3_ANDROID_BASEDIR", BinariesDir, 1 ) != 0 )
		Ok = false;
	if( Ok && chdir( BinariesDir ) != 0 )
	{
		LOGE( "chdir(%s) failed: %s", BinariesDir, strerror(errno) );
		Ok = false;
	}
	if( Ok )
		LOGI( "game folder %s, working directory %s, home %s", DataRoot, BinariesDir, HomeDir );
	else
		LOGE( "process set-up failed (game folder %s)", DataRoot ? DataRoot : "?" );

	if( DataRoot )
		Env->ReleaseStringUTFChars( DataRootString, DataRoot );
	if( HomeDir )
		Env->ReleaseStringUTFChars( HomeDirString, HomeDir );
	return Ok ? JNI_TRUE : JNI_FALSE;
}
