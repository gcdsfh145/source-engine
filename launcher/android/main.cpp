/*
Copyright (C) 2022 nillerusr

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of 
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.
*/

#include <stdio.h>
#include <string.h>
#include <dlfcn.h>
#include <jni.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <SDL3/SDL_hints.h>
#include "tier0/dbg.h"
#include "tier0/threadtools.h"

char *LauncherArgv[512];
char java_args[4096];
int iLastArgs = 0;

extern void InitCrashHandler();
DLL_EXPORT int LauncherMain( int argc, char **argv ); // from launcher.cpp

DLL_EXPORT int Java_com_valvesoftware_ValveActivity2_setenv(JNIEnv *jenv, jclass *jclass, jstring env, jstring value, jint over)
{
	if ( !env || !value )
		return -1;
	const char *pszEnv = jenv->GetStringUTFChars( env, NULL );
	const char *pszVal = jenv->GetStringUTFChars( value, NULL );
	Msg( "Java_com_valvesoftware_ValveActivity2_setenv %s=%s\n", pszEnv ? pszEnv : "", pszVal ? pszVal : "" );
	int rc = ( pszEnv && pszEnv[0] ) ? setenv( pszEnv, pszVal ? pszVal : "", over ) : -1;
	if ( pszEnv ) jenv->ReleaseStringUTFChars( env, pszEnv );
	if ( pszVal ) jenv->ReleaseStringUTFChars( value, pszVal );
	return rc;
}

DLL_EXPORT void Java_com_valvesoftware_ValveActivity2_nativeOnActivityResult()
{
//	Msg( "Java_com_valvesoftware_ValveActivity_nativeOnActivityResult\n" );
}

DLL_EXPORT void Java_com_valvesoftware_ValveActivity2_setArgs(JNIEnv *env, jclass *clazz, jstring str)
{
	java_args[0] = '\0';
	if ( !str )
		return;
	const char *pszArgs = env->GetStringUTFChars( str, NULL );
	if ( pszArgs )
	{
		strncpy( java_args, pszArgs, sizeof( java_args ) - 1 );
		java_args[sizeof( java_args ) - 1] = '\0';
		Msg( "Java_com_valvesoftware_ValveActivity2_setArgs: %s\n", java_args );
		env->ReleaseStringUTFChars( str, pszArgs );
	}
}

void SetLauncherArgs()
{
#define D(a) do { if ( iLastArgs < 511 ) LauncherArgv[iLastArgs++] = (char*)(a); } while ( 0 )

	iLastArgs = 0;

	static char binPath[2048];
	const char *pszDataPath = getenv( "APP_DATA_PATH" );
	snprintf( binPath, sizeof( binPath ), "%s/hl2_linux", pszDataPath ? pszDataPath : "" );
	D( binPath );

	D( "-nouserclip" );

	// Shell-like tokenizer supporting whitespace (\t\r\n ) and quoted args ("..." / '...')
	bool bHasWindowed = false;
	char *p = java_args;
	while ( *p && iLastArgs < 507 )
	{
		while ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' )
			++p;
		if ( !*p )
			break;

		char *dst = p;
		char *argStart = dst;
		char quote = 0;
		while ( *p )
		{
			if ( quote )
			{
				if ( *p == quote )
				{
					quote = 0;
					++p;
				}
				else if ( *p == '\\' && quote == '"' && p[1] )
				{
					*dst++ = p[1];
					p += 2;
				}
				else
				{
					*dst++ = *p++;
				}
			}
			else if ( *p == '"' || *p == '\'' )
			{
				quote = *p++;
			}
			else if ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' )
			{
				++p;
				break;
			}
			else
			{
				*dst++ = *p++;
			}
		}
		*dst = '\0';

		if ( argStart[0] )
		{
			if ( strcmp( argStart, "-windowed" ) == 0 || strcmp( argStart, "-sw" ) == 0 )
				bHasWindowed = true;
			D( argStart );
		}
	}

	if ( !bHasWindowed )
		D( "-fullscreen" );
	D( "-nosteam" );
	D( "-insecure" );
	LauncherArgv[iLastArgs] = NULL;

#undef D
}

float GetTotalMemory()
{
	int64_t mem = 0;

	char meminfo[8196] = { 0 };
	FILE *f = fopen("/proc/meminfo", "r");
	if( !f )
		return 0.f;

	size_t size = fread(meminfo, 1, sizeof(meminfo), f);
	if( !size )
		return 0.f;

	char *s = strstr(meminfo, "MemTotal:");

	if( !s ) return 0.f;

	sscanf(s+9, "%lld", &mem);
	fclose(f);

	return mem/1024/1024.f;
}

void android_property_print(const char *name)
{
	char prop[1024];

	char strValue[64];
	memset (strValue, 0, 64);
	snprintf(prop, sizeof(prop), "getprop %s", name);
	FILE *fp = NULL;
	fp = popen(prop, "r");
	if (!fp) return;

	fgets(strValue, sizeof(strValue), fp);
	pclose(fp);
	fp = NULL;

	Msg("prop %s=%s", name, strValue);
}


DLL_EXPORT int LauncherMainAndroid( int argc, char **argv )
{
	InitCrashHandler();

	Msg("GetTotalMemory() = %.2f \n", GetTotalMemory());

	android_property_print("ro.build.version.sdk");
	android_property_print("ro.product.device");
	android_property_print("ro.product.manufacturer");
	android_property_print("ro.product.model");
	android_property_print("ro.product.name");

	SetLauncherArgs();

	SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
	DeclareCurrentThreadIsMainThread(); // Init thread propertly on Android

	return LauncherMain(iLastArgs, LauncherArgv);
}
