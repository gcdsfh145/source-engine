//========= Half-Life 2 20th Anniversary Workshop (Android JNI Bridge) =======//
//
// Purpose: Android JVM network (HTTPS, WSS/TLS), RSA/AES-256 crypto,
//          SteamPipe chunk decompression (Zip/Gzip/VZ-LZMA), image decode,
//          and built-in QR code rasterizer.
//
//=============================================================================

#include "WorkshopJniBridge.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <algorithm>
#include <mutex>

#include <zlib.h>
#include "tier1/lzmaDecoder.h"
#include "tier1/checksum_sha1.h"

#ifdef __ANDROID__
#include <jni.h>
#include <SDL3/SDL_system.h>
#endif

// Decode JPEG/PNG preview images with bundled stb_image (header-only).
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#include "stb/stb_image.h"

// Note: intentionally NOT including tier0/memdbgon.h because we use STL + stb.

namespace WorkshopJni
{

namespace
{

#ifdef __ANDROID__
JavaVM *g_pJavaVM = nullptr;
std::mutex g_JniInitMutex;

class CJniEnvScope
{
public:
	CJniEnvScope() : m_env( nullptr ), m_attached( false )
	{
		if ( !g_pJavaVM )
		{
			InitFromCurrentThread();
		}
		if ( !g_pJavaVM )
			return;

		jint res = g_pJavaVM->GetEnv( reinterpret_cast<void **>( &m_env ), JNI_VERSION_1_6 );
		if ( res == JNI_EDETACHED )
		{
			if ( g_pJavaVM->AttachCurrentThread( &m_env, nullptr ) == JNI_OK )
			{
				m_attached = true;
			}
		}
	}

	~CJniEnvScope()
	{
		if ( m_attached && g_pJavaVM )
		{
			g_pJavaVM->DetachCurrentThread();
		}
	}

	JNIEnv *Get() const { return m_env; }

private:
	JNIEnv *m_env;
	bool m_attached;
};

static std::string ConsumeJniException( JNIEnv *env )
{
	if ( !env || !env->ExceptionCheck() )
		return std::string();

	jthrowable exc = env->ExceptionOccurred();
	env->ExceptionClear();
	if ( !exc )
		return "Java exception";

	std::string msg = "Java exception";
	jclass cls = env->GetObjectClass( exc );
	if ( cls )
	{
		jmethodID toStr = env->GetMethodID( cls, "toString", "()Ljava/lang/String;" );
		if ( toStr )
		{
			jstring jmsg = (jstring)env->CallObjectMethod( exc, toStr );
			if ( jmsg )
			{
				const char *utf = env->GetStringUTFChars( jmsg, nullptr );
				if ( utf )
				{
					msg = utf;
					env->ReleaseStringUTFChars( jmsg, utf );
				}
				env->DeleteLocalRef( jmsg );
			}
		}
		env->DeleteLocalRef( cls );
	}
	env->DeleteLocalRef( exc );
	return msg;
}

static jobject CreateJavaProxy( JNIEnv *env, const HttpProxyConfig &proxy, std::string &outError )
{
	if ( !proxy.IsEnabled() )
		return nullptr;

	jclass isaCls = env->FindClass( "java/net/InetSocketAddress" );
	jclass proxyCls = env->FindClass( "java/net/Proxy" );
	jclass typeCls = env->FindClass( "java/net/Proxy$Type" );
	if ( !isaCls || !proxyCls || !typeCls )
	{
		outError = ConsumeJniException( env );
		return nullptr;
	}

	jmethodID isaCtor = env->GetMethodID( isaCls, "<init>", "(Ljava/lang/String;I)V" );
	jfieldID httpField = env->GetStaticFieldID( typeCls, "HTTP", "Ljava/net/Proxy$Type;" );
	jmethodID proxyCtor = env->GetMethodID( proxyCls, "<init>", "(Ljava/net/Proxy$Type;Ljava/net/SocketAddress;)V" );

	jstring jhost = env->NewStringUTF( proxy.host.c_str() );
	jobject jisa = env->NewObject( isaCls, isaCtor, jhost, (jint)proxy.port );
	jobject jtype = env->GetStaticObjectField( typeCls, httpField );
	jobject jproxy = env->NewObject( proxyCls, proxyCtor, jtype, jisa );

	env->DeleteLocalRef( jhost );
	env->DeleteLocalRef( jisa );
	env->DeleteLocalRef( jtype );
	env->DeleteLocalRef( isaCls );
	env->DeleteLocalRef( proxyCls );
	env->DeleteLocalRef( typeCls );

	if ( env->ExceptionCheck() )
	{
		outError = ConsumeJniException( env );
		if ( jproxy ) env->DeleteLocalRef( jproxy );
		return nullptr;
	}
	return jproxy;
}
#endif // __ANDROID__

static uint16_t ReadLE16( const uint8_t *p )
{
	return (uint16_t)p[0] | ( (uint16_t)p[1] << 8 );
}

static uint32_t ReadLE32( const uint8_t *p )
{
	return (uint32_t)p[0] | ( (uint32_t)p[1] << 8 ) | ( (uint32_t)p[2] << 16 ) | ( (uint32_t)p[3] << 24 );
}

static std::string Base64EncodeRaw( const uint8_t *data, size_t len )
{
	static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve( ( ( len + 2 ) / 3 ) * 4 );
	for ( size_t i = 0; i < len; i += 3 )
	{
		uint32_t v = (uint32_t)data[i] << 16;
		if ( i + 1 < len ) v |= (uint32_t)data[i + 1] << 8;
		if ( i + 2 < len ) v |= (uint32_t)data[i + 2];
		out.push_back( kTable[( v >> 18 ) & 63] );
		out.push_back( kTable[( v >> 12 ) & 63] );
		out.push_back( ( i + 1 < len ) ? kTable[( v >> 6 ) & 63] : '=' );
		out.push_back( ( i + 2 < len ) ? kTable[v & 63] : '=' );
	}
	return out;
}

} // anonymous namespace

void InitFromCurrentThread()
{
#ifdef __ANDROID__
	std::lock_guard<std::mutex> lock( g_JniInitMutex );
	if ( g_pJavaVM )
		return;
	JNIEnv *env = reinterpret_cast<JNIEnv *>( SDL_GetAndroidJNIEnv() );
	if ( env )
	{
		env->GetJavaVM( &g_pJavaVM );
	}
#endif
}

bool IsAvailable()
{
#ifdef __ANDROID__
	if ( !g_pJavaVM )
		InitFromCurrentThread();
	return g_pJavaVM != nullptr;
#else
	return false;
#endif
}

bool HttpRequest(
	const std::string &method,
	const std::string &url,
	const std::vector<std::pair<std::string, std::string>> &headers,
	const uint8_t *bodyData,
	size_t bodySize,
	const HttpProxyConfig &proxy,
	HttpResponse &outResp,
	HttpProgressFn progressCb,
	int timeoutMs )
{
	outResp = HttpResponse();

#ifndef __ANDROID__
	outResp.error = "Android JNI bridge unavailable on non-Android build";
	return false;
#else
	CJniEnvScope scope;
	JNIEnv *env = scope.Get();
	if ( !env )
	{
		outResp.error = "Failed to obtain Android JNIEnv";
		return false;
	}

	env->PushLocalFrame( 64 );

	jobject conn = nullptr;
	jobject inStream = nullptr;
	bool ok = false;

	do
	{
		jclass urlCls = env->FindClass( "java/net/URL" );
		jclass httpCls = env->FindClass( "java/net/HttpURLConnection" );
		jclass inCls = env->FindClass( "java/io/InputStream" );
		jclass outCls = env->FindClass( "java/io/OutputStream" );
		if ( !urlCls || !httpCls || !inCls || !outCls )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		jmethodID urlCtor = env->GetMethodID( urlCls, "<init>", "(Ljava/lang/String;)V" );
		jstring jurl = env->NewStringUTF( url.c_str() );
		jobject urlObj = env->NewObject( urlCls, urlCtor, jurl );
		if ( env->ExceptionCheck() || !urlObj )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		if ( proxy.IsEnabled() )
		{
			jobject jproxy = CreateJavaProxy( env, proxy, outResp.error );
			if ( !jproxy )
				break;
			jmethodID openProxy = env->GetMethodID( urlCls, "openConnection", "(Ljava/net/Proxy;)Ljava/net/URLConnection;" );
			conn = env->CallObjectMethod( urlObj, openProxy, jproxy );
		}
		else
		{
			jmethodID openConn = env->GetMethodID( urlCls, "openConnection", "()Ljava/net/URLConnection;" );
			conn = env->CallObjectMethod( urlObj, openConn );
		}

		if ( env->ExceptionCheck() || !conn )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		jmethodID setMethod = env->GetMethodID( httpCls, "setRequestMethod", "(Ljava/lang/String;)V" );
		jmethodID setConnTimeout = env->GetMethodID( httpCls, "setConnectTimeout", "(I)V" );
		jmethodID setReadTimeout = env->GetMethodID( httpCls, "setReadTimeout", "(I)V" );
		jmethodID setFollow = env->GetMethodID( httpCls, "setInstanceFollowRedirects", "(Z)V" );
		jmethodID setReqProp = env->GetMethodID( httpCls, "setRequestProperty", "(Ljava/lang/String;Ljava/lang/String;)V" );
		jmethodID setDoOut = env->GetMethodID( httpCls, "setDoOutput", "(Z)V" );

		jstring jmethod = env->NewStringUTF( method.c_str() );
		env->CallVoidMethod( conn, setMethod, jmethod );
		env->CallVoidMethod( conn, setConnTimeout, (jint)timeoutMs );
		env->CallVoidMethod( conn, setReadTimeout, (jint)timeoutMs );
		env->CallVoidMethod( conn, setFollow, JNI_TRUE );

		jstring jUaKey = env->NewStringUTF( "User-Agent" );
		jstring jUaVal = env->NewStringUTF( "Valve/Steam HTTP Client 1.0" );
		env->CallVoidMethod( conn, setReqProp, jUaKey, jUaVal );

		for ( const auto &kv : headers )
		{
			jstring jk = env->NewStringUTF( kv.first.c_str() );
			jstring jv = env->NewStringUTF( kv.second.c_str() );
			env->CallVoidMethod( conn, setReqProp, jk, jv );
			env->DeleteLocalRef( jk );
			env->DeleteLocalRef( jv );
		}

		if ( env->ExceptionCheck() )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		if ( bodyData && bodySize > 0 )
		{
			env->CallVoidMethod( conn, setDoOut, JNI_TRUE );
			jmethodID getOut = env->GetMethodID( httpCls, "getOutputStream", "()Ljava/io/OutputStream;" );
			jobject os = env->CallObjectMethod( conn, getOut );
			if ( env->ExceptionCheck() || !os )
			{
				outResp.error = ConsumeJniException( env );
				break;
			}
			jbyteArray jbody = env->NewByteArray( (jsize)bodySize );
			env->SetByteArrayRegion( jbody, 0, (jsize)bodySize, reinterpret_cast<const jbyte *>( bodyData ) );
			jmethodID writeMid = env->GetMethodID( outCls, "write", "([B)V" );
			jmethodID flushMid = env->GetMethodID( outCls, "flush", "()V" );
			jmethodID closeOutMid = env->GetMethodID( outCls, "close", "()V" );
			env->CallVoidMethod( os, writeMid, jbody );
			env->CallVoidMethod( os, flushMid );
			env->CallVoidMethod( os, closeOutMid );
			env->DeleteLocalRef( jbody );
			env->DeleteLocalRef( os );
			if ( env->ExceptionCheck() )
			{
				outResp.error = ConsumeJniException( env );
				break;
			}
		}

		jmethodID getRespCode = env->GetMethodID( httpCls, "getResponseCode", "()I" );
		outResp.statusCode = (int)env->CallIntMethod( conn, getRespCode );
		if ( env->ExceptionCheck() )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		jmethodID getContentLen = env->GetMethodID( httpCls, "getContentLengthLong", "()J" );
		jlong contentLen = env->CallLongMethod( conn, getContentLen );
		if ( env->ExceptionCheck() )
		{
			env->ExceptionClear();
			contentLen = -1;
		}

		if ( outResp.statusCode >= 200 && outResp.statusCode < 400 )
		{
			jmethodID getIn = env->GetMethodID( httpCls, "getInputStream", "()Ljava/io/InputStream;" );
			inStream = env->CallObjectMethod( conn, getIn );
		}
		else
		{
			jmethodID getErr = env->GetMethodID( httpCls, "getErrorStream", "()Ljava/io/InputStream;" );
			inStream = env->CallObjectMethod( conn, getErr );
		}

		if ( env->ExceptionCheck() )
		{
			outResp.error = ConsumeJniException( env );
			break;
		}

		if ( inStream )
		{
			if ( contentLen > 0 && contentLen < 256 * 1024 * 1024 )
			{
				outResp.body.reserve( (size_t)contentLen );
			}

			jmethodID readMid = env->GetMethodID( inCls, "read", "([B)I" );
			jmethodID closeInMid = env->GetMethodID( inCls, "close", "()V" );
			const jsize kBufSize = 32768;
			jbyteArray jbuf = env->NewByteArray( kBufSize );
			std::vector<uint8_t> tmp( kBufSize );
			bool cancelled = false;

			while ( true )
			{
				jint n = env->CallIntMethod( inStream, readMid, jbuf );
				if ( env->ExceptionCheck() )
				{
					outResp.error = ConsumeJniException( env );
					cancelled = true;
					break;
				}
				if ( n <= 0 )
					break;

				env->GetByteArrayRegion( jbuf, 0, n, reinterpret_cast<jbyte *>( tmp.data() ) );
				outResp.body.insert( outResp.body.end(), tmp.data(), tmp.data() + n );

				if ( progressCb )
				{
					uint64_t total = ( contentLen > 0 ) ? (uint64_t)contentLen : 0;
					if ( !progressCb( (uint64_t)outResp.body.size(), total ) )
					{
						outResp.error = "Cancelled";
						cancelled = true;
						break;
					}
				}
			}

			env->CallVoidMethod( inStream, closeInMid );
			if ( env->ExceptionCheck() ) env->ExceptionClear();
			env->DeleteLocalRef( jbuf );

			if ( cancelled )
				break;
		}

		ok = true;
	}
	while ( false );

	if ( conn )
	{
		jclass httpCls = env->FindClass( "java/net/HttpURLConnection" );
		if ( httpCls )
		{
			jmethodID disc = env->GetMethodID( httpCls, "disconnect", "()V" );
			env->CallVoidMethod( conn, disc );
			if ( env->ExceptionCheck() ) env->ExceptionClear();
		}
	}

	env->PopLocalFrame( nullptr );
	return ok;
#endif
}

bool RsaEncryptPkcs1(
	const std::string &modulusHex,
	const std::string &exponentHex,
	const std::string &plaintext,
	std::vector<uint8_t> &outCiphertext,
	std::string &outError )
{
	outCiphertext.clear();
#ifndef __ANDROID__
	outError = "Android JNI unavailable";
	return false;
#else
	CJniEnvScope scope;
	JNIEnv *env = scope.Get();
	if ( !env )
	{
		outError = "Failed to obtain JNIEnv";
		return false;
	}

	env->PushLocalFrame( 32 );
	bool ok = false;
	do
	{
		jclass bigIntCls = env->FindClass( "java/math/BigInteger" );
		jclass specCls = env->FindClass( "java/security/spec/RSAPublicKeySpec" );
		jclass kfCls = env->FindClass( "java/security/KeyFactory" );
		jclass cipherCls = env->FindClass( "javax/crypto/Cipher" );
		if ( !bigIntCls || !specCls || !kfCls || !cipherCls )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jmethodID biCtor = env->GetMethodID( bigIntCls, "<init>", "(Ljava/lang/String;I)V" );
		jobject jmod = env->NewObject( bigIntCls, biCtor, env->NewStringUTF( modulusHex.c_str() ), (jint)16 );
		jobject jexp = env->NewObject( bigIntCls, biCtor, env->NewStringUTF( exponentHex.c_str() ), (jint)16 );

		jmethodID specCtor = env->GetMethodID( specCls, "<init>", "(Ljava/math/BigInteger;Ljava/math/BigInteger;)V" );
		jobject jspec = env->NewObject( specCls, specCtor, jmod, jexp );

		jmethodID kfGet = env->GetStaticMethodID( kfCls, "getInstance", "(Ljava/lang/String;)Ljava/security/KeyFactory;" );
		jobject jkf = env->CallStaticObjectMethod( kfCls, kfGet, env->NewStringUTF( "RSA" ) );
		jmethodID kfGen = env->GetMethodID( kfCls, "generatePublic", "(Ljava/security/spec/KeySpec;)Ljava/security/PublicKey;" );
		jobject jpub = env->CallObjectMethod( jkf, kfGen, jspec );

		jmethodID cGet = env->GetStaticMethodID( cipherCls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;" );
		jobject jcipher = env->CallStaticObjectMethod( cipherCls, cGet, env->NewStringUTF( "RSA/ECB/PKCS1Padding" ) );
		jmethodID cInit = env->GetMethodID( cipherCls, "init", "(ILjava/security/Key;)V" );
		env->CallVoidMethod( jcipher, cInit, (jint)1 /* Cipher.ENCRYPT_MODE */, jpub );

		jbyteArray jin = env->NewByteArray( (jsize)plaintext.size() );
		env->SetByteArrayRegion( jin, 0, (jsize)plaintext.size(), reinterpret_cast<const jbyte *>( plaintext.data() ) );

		jmethodID doFinal = env->GetMethodID( cipherCls, "doFinal", "([B)[B" );
		jbyteArray jout = (jbyteArray)env->CallObjectMethod( jcipher, doFinal, jin );
		if ( env->ExceptionCheck() || !jout )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jsize outLen = env->GetArrayLength( jout );
		outCiphertext.resize( (size_t)outLen );
		env->GetByteArrayRegion( jout, 0, outLen, reinterpret_cast<jbyte *>( outCiphertext.data() ) );
		ok = true;
	}
	while ( false );

	env->PopLocalFrame( nullptr );
	return ok;
#endif
}

bool Aes256EcbDecryptBlock(
	const uint8_t key32[32],
	const uint8_t inBlock[16],
	uint8_t outBlock[16],
	std::string &outError )
{
#ifndef __ANDROID__
	outError = "Android JNI unavailable";
	return false;
#else
	CJniEnvScope scope;
	JNIEnv *env = scope.Get();
	if ( !env )
	{
		outError = "Failed to obtain JNIEnv";
		return false;
	}

	env->PushLocalFrame( 24 );
	bool ok = false;
	do
	{
		jclass sksCls = env->FindClass( "javax/crypto/spec/SecretKeySpec" );
		jclass cipherCls = env->FindClass( "javax/crypto/Cipher" );
		if ( !sksCls || !cipherCls )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jbyteArray jkey = env->NewByteArray( 32 );
		env->SetByteArrayRegion( jkey, 0, 32, reinterpret_cast<const jbyte *>( key32 ) );
		jmethodID sksCtor = env->GetMethodID( sksCls, "<init>", "([BLjava/lang/String;)V" );
		jobject jsks = env->NewObject( sksCls, sksCtor, jkey, env->NewStringUTF( "AES" ) );

		jmethodID cGet = env->GetStaticMethodID( cipherCls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;" );
		jobject jcipher = env->CallStaticObjectMethod( cipherCls, cGet, env->NewStringUTF( "AES/ECB/NoPadding" ) );
		jmethodID cInit = env->GetMethodID( cipherCls, "init", "(ILjava/security/Key;)V" );
		env->CallVoidMethod( jcipher, cInit, (jint)2 /* Cipher.DECRYPT_MODE */, jsks );

		jbyteArray jin = env->NewByteArray( 16 );
		env->SetByteArrayRegion( jin, 0, 16, reinterpret_cast<const jbyte *>( inBlock ) );

		jmethodID doFinal = env->GetMethodID( cipherCls, "doFinal", "([B)[B" );
		jbyteArray jout = (jbyteArray)env->CallObjectMethod( jcipher, doFinal, jin );
		if ( env->ExceptionCheck() || !jout || env->GetArrayLength( jout ) < 16 )
		{
			outError = ConsumeJniException( env );
			if ( outError.empty() ) outError = "AES-ECB decrypt returned < 16 bytes";
			break;
		}
		env->GetByteArrayRegion( jout, 0, 16, reinterpret_cast<jbyte *>( outBlock ) );
		ok = true;
	}
	while ( false );

	env->PopLocalFrame( nullptr );
	return ok;
#endif
}

bool Aes256CbcDecrypt(
	const uint8_t key32[32],
	const uint8_t iv16[16],
	const uint8_t *ciphertext,
	size_t ciphertextLen,
	std::vector<uint8_t> &outPlaintext,
	std::string &outError )
{
	outPlaintext.clear();
#ifndef __ANDROID__
	outError = "Android JNI unavailable";
	return false;
#else
	CJniEnvScope scope;
	JNIEnv *env = scope.Get();
	if ( !env )
	{
		outError = "Failed to obtain JNIEnv";
		return false;
	}

	env->PushLocalFrame( 24 );
	bool ok = false;
	do
	{
		jclass sksCls = env->FindClass( "javax/crypto/spec/SecretKeySpec" );
		jclass ivCls = env->FindClass( "javax/crypto/spec/IvParameterSpec" );
		jclass cipherCls = env->FindClass( "javax/crypto/Cipher" );
		if ( !sksCls || !ivCls || !cipherCls )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jbyteArray jkey = env->NewByteArray( 32 );
		env->SetByteArrayRegion( jkey, 0, 32, reinterpret_cast<const jbyte *>( key32 ) );
		jmethodID sksCtor = env->GetMethodID( sksCls, "<init>", "([BLjava/lang/String;)V" );
		jobject jsks = env->NewObject( sksCls, sksCtor, jkey, env->NewStringUTF( "AES" ) );

		jbyteArray jiv = env->NewByteArray( 16 );
		env->SetByteArrayRegion( jiv, 0, 16, reinterpret_cast<const jbyte *>( iv16 ) );
		jmethodID ivCtor = env->GetMethodID( ivCls, "<init>", "([B)V" );
		jobject jivObj = env->NewObject( ivCls, ivCtor, jiv );

		jmethodID cGet = env->GetStaticMethodID( cipherCls, "getInstance", "(Ljava/lang/String;)Ljavax/crypto/Cipher;" );
		jobject jcipher = env->CallStaticObjectMethod( cipherCls, cGet, env->NewStringUTF( "AES/CBC/PKCS5Padding" ) );
		jmethodID cInit = env->GetMethodID( cipherCls, "init", "(ILjava/security/Key;Ljava/security/spec/AlgorithmParameterSpec;)V" );
		env->CallVoidMethod( jcipher, cInit, (jint)2 /* Cipher.DECRYPT_MODE */, jsks, jivObj );

		jbyteArray jin = env->NewByteArray( (jsize)ciphertextLen );
		env->SetByteArrayRegion( jin, 0, (jsize)ciphertextLen, reinterpret_cast<const jbyte *>( ciphertext ) );

		jmethodID doFinal = env->GetMethodID( cipherCls, "doFinal", "([B)[B" );
		jbyteArray jout = (jbyteArray)env->CallObjectMethod( jcipher, doFinal, jin );
		if ( env->ExceptionCheck() || !jout )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jsize outLen = env->GetArrayLength( jout );
		outPlaintext.resize( (size_t)outLen );
		if ( outLen > 0 )
		{
			env->GetByteArrayRegion( jout, 0, outLen, reinterpret_cast<jbyte *>( outPlaintext.data() ) );
		}
		ok = true;
	}
	while ( false );

	env->PopLocalFrame( nullptr );
	return ok;
#endif
}

bool SteamSymmetricDecrypt(
	const uint8_t key32[32],
	const uint8_t *input,
	size_t inputLen,
	std::vector<uint8_t> &outPlaintext,
	std::string &outError )
{
	if ( !input || inputLen < 32 || ( inputLen % 16 ) != 0 )
	{
		outError = "Invalid Steam encrypted buffer size";
		return false;
	}
	uint8_t iv[16];
	if ( !Aes256EcbDecryptBlock( key32, input, iv, outError ) )
		return false;
	return Aes256CbcDecrypt( key32, iv, input + 16, inputLen - 16, outPlaintext, outError );
}

// ============================================================================
// RFC 6455 WebSocket over Android SSLSocket
// ============================================================================

struct CWebSocketClient::Impl
{
#ifdef __ANDROID__
	jobject socketGlobal = nullptr;
	jobject inGlobal = nullptr;
	jobject outGlobal = nullptr;
#endif
	bool connected = false;
	uint32_t maskSeed = 0x5A3C9617u;

	bool WriteAll( const uint8_t *data, size_t len, std::string &outError )
	{
#ifndef __ANDROID__
		outError = "Android JNI unavailable";
		return false;
#else
		if ( !connected || !outGlobal )
		{
			outError = "WebSocket not connected";
			return false;
		}
		CJniEnvScope scope;
		JNIEnv *env = scope.Get();
		if ( !env ) { outError = "No JNIEnv"; return false; }

		env->PushLocalFrame( 16 );
		jclass outCls = env->FindClass( "java/io/OutputStream" );
		jmethodID writeMid = env->GetMethodID( outCls, "write", "([BII)V" );
		jmethodID flushMid = env->GetMethodID( outCls, "flush", "()V" );

		jbyteArray arr = env->NewByteArray( (jsize)len );
		env->SetByteArrayRegion( arr, 0, (jsize)len, reinterpret_cast<const jbyte *>( data ) );
		env->CallVoidMethod( outGlobal, writeMid, arr, (jint)0, (jint)len );
		env->CallVoidMethod( outGlobal, flushMid );

		bool ok = true;
		if ( env->ExceptionCheck() )
		{
			outError = ConsumeJniException( env );
			ok = false;
		}
		env->PopLocalFrame( nullptr );
		return ok;
#endif
	}

	bool ReadExact( uint8_t *dst, size_t len, int timeoutMs, std::string &outError )
	{
#ifndef __ANDROID__
		outError = "Android JNI unavailable";
		return false;
#else
		if ( !connected || !inGlobal || !socketGlobal )
		{
			outError = "WebSocket not connected";
			return false;
		}
		CJniEnvScope scope;
		JNIEnv *env = scope.Get();
		if ( !env ) { outError = "No JNIEnv"; return false; }

		env->PushLocalFrame( 16 );
		jclass sockCls = env->FindClass( "java/net/Socket" );
		jmethodID setSoTimeout = env->GetMethodID( sockCls, "setSoTimeout", "(I)V" );
		env->CallVoidMethod( socketGlobal, setSoTimeout, (jint)timeoutMs );
		if ( env->ExceptionCheck() )
		{
			outError = ConsumeJniException( env );
			env->PopLocalFrame( nullptr );
			return false;
		}

		jclass inCls = env->FindClass( "java/io/InputStream" );
		jmethodID readMid = env->GetMethodID( inCls, "read", "([BII)I" );
		const jsize kChunk = 16384;
		jbyteArray buf = env->NewByteArray( kChunk );

		size_t got = 0;
		bool ok = true;
		while ( got < len )
		{
			jsize want = (jsize)std::min<size_t>( len - got, (size_t)kChunk );
			jint r = env->CallIntMethod( inGlobal, readMid, buf, (jint)0, want );
			if ( env->ExceptionCheck() )
			{
				outError = ConsumeJniException( env );
				ok = false;
				break;
			}
			if ( r <= 0 )
			{
				outError = "WebSocket EOF";
				ok = false;
				break;
			}
			env->GetByteArrayRegion( buf, 0, r, reinterpret_cast<jbyte *>( dst + got ) );
			got += (size_t)r;
		}
		env->PopLocalFrame( nullptr );
		return ok;
#endif
	}

	bool ReadHttpHeaderBlock( std::string &outHeaders, int timeoutMs, std::string &outError )
	{
		outHeaders.clear();
		uint8_t ch = 0;
		while ( outHeaders.size() < 16384 )
		{
			if ( !ReadExact( &ch, 1, timeoutMs, outError ) )
				return false;
			outHeaders.push_back( (char)ch );
			size_t n = outHeaders.size();
			if ( n >= 4 &&
				outHeaders[n - 4] == '\r' && outHeaders[n - 3] == '\n' &&
				outHeaders[n - 2] == '\r' && outHeaders[n - 1] == '\n' )
			{
				return true;
			}
		}
		outError = "HTTP upgrade response header too large";
		return false;
	}

	bool SendFrame( uint8_t opcode, const uint8_t *payload, size_t len, std::string &outError )
	{
		std::vector<uint8_t> frame;
		frame.reserve( 14 + len );
		frame.push_back( (uint8_t)( 0x80 | ( opcode & 0x0F ) ) ); // FIN=1

		if ( len <= 125 )
		{
			frame.push_back( (uint8_t)( 0x80 | len ) );
		}
		else if ( len <= 65535 )
		{
			frame.push_back( 0x80 | 126 );
			frame.push_back( (uint8_t)( ( len >> 8 ) & 0xFF ) );
			frame.push_back( (uint8_t)( len & 0xFF ) );
		}
		else
		{
			frame.push_back( 0x80 | 127 );
			for ( int shift = 56; shift >= 0; shift -= 8 )
			{
				frame.push_back( (uint8_t)( ( (uint64_t)len >> shift ) & 0xFF ) );
			}
		}

		// Simple xorshift mask key (client->server frames MUST be masked per RFC 6455).
		maskSeed ^= maskSeed << 13;
		maskSeed ^= maskSeed >> 17;
		maskSeed ^= maskSeed << 5;
		uint8_t mask[4] = {
			(uint8_t)( maskSeed & 0xFF ),
			(uint8_t)( ( maskSeed >> 8 ) & 0xFF ),
			(uint8_t)( ( maskSeed >> 16 ) & 0xFF ),
			(uint8_t)( ( maskSeed >> 24 ) & 0xFF )
		};
		frame.insert( frame.end(), mask, mask + 4 );

		size_t base = frame.size();
		frame.resize( base + len );
		for ( size_t i = 0; i < len; ++i )
		{
			frame[base + i] = payload[i] ^ mask[i & 3];
		}

		return WriteAll( frame.data(), frame.size(), outError );
	}
};

CWebSocketClient::CWebSocketClient() : m_pImpl( new Impl() ) {}
CWebSocketClient::~CWebSocketClient()
{
	Close();
	delete m_pImpl;
}

bool CWebSocketClient::IsConnected() const
{
	return m_pImpl && m_pImpl->connected;
}

void CWebSocketClient::Close()
{
	if ( !m_pImpl )
		return;
#ifdef __ANDROID__
	if ( m_pImpl->socketGlobal || m_pImpl->inGlobal || m_pImpl->outGlobal )
	{
		CJniEnvScope scope;
		JNIEnv *env = scope.Get();
		if ( env )
		{
			if ( m_pImpl->socketGlobal )
			{
				jclass sockCls = env->FindClass( "java/net/Socket" );
				if ( sockCls )
				{
					jmethodID closeMid = env->GetMethodID( sockCls, "close", "()V" );
					env->CallVoidMethod( m_pImpl->socketGlobal, closeMid );
					if ( env->ExceptionCheck() ) env->ExceptionClear();
					env->DeleteLocalRef( sockCls );
				}
				env->DeleteGlobalRef( m_pImpl->socketGlobal );
			}
			if ( m_pImpl->inGlobal ) env->DeleteGlobalRef( m_pImpl->inGlobal );
			if ( m_pImpl->outGlobal ) env->DeleteGlobalRef( m_pImpl->outGlobal );
		}
		m_pImpl->socketGlobal = nullptr;
		m_pImpl->inGlobal = nullptr;
		m_pImpl->outGlobal = nullptr;
	}
#endif
	m_pImpl->connected = false;
}

bool CWebSocketClient::Connect( const std::string &host, int port, const std::string &path,
	const HttpProxyConfig &proxy, int timeoutMs, std::string &outError )
{
	Close();
#ifndef __ANDROID__
	outError = "Android JNI unavailable";
	return false;
#else
	CJniEnvScope scope;
	JNIEnv *env = scope.Get();
	if ( !env )
	{
		outError = "Failed to obtain JNIEnv";
		return false;
	}

	env->PushLocalFrame( 48 );
	bool ok = false;
	do
	{
		jclass sslFacCls = env->FindClass( "javax/net/ssl/SSLSocketFactory" );
		jclass sockCls = env->FindClass( "java/net/Socket" );
		jclass isaCls = env->FindClass( "java/net/InetSocketAddress" );
		jclass sslSockCls = env->FindClass( "javax/net/ssl/SSLSocket" );
		if ( !sslFacCls || !sockCls || !isaCls || !sslSockCls )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jmethodID getDefFac = env->GetStaticMethodID( sslFacCls, "getDefault", "()Ljavax/net/SocketFactory;" );
		jobject factory = env->CallStaticObjectMethod( sslFacCls, getDefFac );
		jmethodID isaCtor = env->GetMethodID( isaCls, "<init>", "(Ljava/lang/String;I)V" );
		jmethodID connectMid = env->GetMethodID( sockCls, "connect", "(Ljava/net/SocketAddress;I)V" );
		jmethodID setSoTimeout = env->GetMethodID( sockCls, "setSoTimeout", "(I)V" );
		jmethodID getIn = env->GetMethodID( sockCls, "getInputStream", "()Ljava/io/InputStream;" );
		jmethodID getOut = env->GetMethodID( sockCls, "getOutputStream", "()Ljava/io/OutputStream;" );

		jobject tlsSocket = nullptr;
		if ( proxy.IsEnabled() )
		{
			// Establish plain TCP connection to proxy, send HTTP CONNECT, then wrap in SSLSocket.
			jmethodID sockCtor = env->GetMethodID( sockCls, "<init>", "()V" );
			jobject rawSock = env->NewObject( sockCls, sockCtor );
			jobject proxyAddr = env->NewObject( isaCls, isaCtor, env->NewStringUTF( proxy.host.c_str() ), (jint)proxy.port );
			env->CallVoidMethod( rawSock, connectMid, proxyAddr, (jint)timeoutMs );
			env->CallVoidMethod( rawSock, setSoTimeout, (jint)timeoutMs );
			if ( env->ExceptionCheck() )
			{
				outError = ConsumeJniException( env );
				break;
			}

			jobject rawOut = env->CallObjectMethod( rawSock, getOut );
			jobject rawIn = env->CallObjectMethod( rawSock, getIn );
			char connectReq[512];
			snprintf( connectReq, sizeof( connectReq ),
				"CONNECT %s:%d HTTP/1.1\r\nHost: %s:%d\r\nProxy-Connection: keep-alive\r\n\r\n",
				host.c_str(), port, host.c_str(), port );

			jclass outCls = env->FindClass( "java/io/OutputStream" );
			jmethodID writeMid = env->GetMethodID( outCls, "write", "([B)V" );
			jmethodID flushMid = env->GetMethodID( outCls, "flush", "()V" );
			jbyteArray jreq = env->NewByteArray( (jsize)strlen( connectReq ) );
			env->SetByteArrayRegion( jreq, 0, (jsize)strlen( connectReq ), reinterpret_cast<const jbyte *>( connectReq ) );
			env->CallVoidMethod( rawOut, writeMid, jreq );
			env->CallVoidMethod( rawOut, flushMid );

			// Read CONNECT response headers until \r\n\r\n.
			jclass inCls = env->FindClass( "java/io/InputStream" );
			jmethodID readByte = env->GetMethodID( inCls, "read", "()I" );
			std::string resp;
			while ( resp.size() < 4096 )
			{
				jint b = env->CallIntMethod( rawIn, readByte );
				if ( env->ExceptionCheck() || b < 0 ) break;
				resp.push_back( (char)b );
				size_t n = resp.size();
				if ( n >= 4 && resp.compare( n - 4, 4, "\r\n\r\n" ) == 0 ) break;
			}
			if ( env->ExceptionCheck() || resp.find( " 200 " ) == std::string::npos )
			{
				outError = env->ExceptionCheck() ? ConsumeJniException( env ) : ( "Proxy CONNECT failed: " + resp.substr( 0, 64 ) );
				break;
			}

			jmethodID wrapMid = env->GetMethodID( sslFacCls, "createSocket",
				"(Ljava/net/Socket;Ljava/lang/String;IZ)Ljava/net/Socket;" );
			tlsSocket = env->CallObjectMethod( factory, wrapMid, rawSock, env->NewStringUTF( host.c_str() ), (jint)port, JNI_TRUE );
		}
		else
		{
			jmethodID createEmpty = env->GetMethodID( sslFacCls, "createSocket", "()Ljava/net/Socket;" );
			tlsSocket = env->CallObjectMethod( factory, createEmpty );
			if ( !env->ExceptionCheck() && tlsSocket )
			{
				jobject targetAddr = env->NewObject( isaCls, isaCtor, env->NewStringUTF( host.c_str() ), (jint)port );
				env->CallVoidMethod( tlsSocket, connectMid, targetAddr, (jint)timeoutMs );
			}
		}

		if ( env->ExceptionCheck() || !tlsSocket )
		{
			outError = ConsumeJniException( env );
			break;
		}

		env->CallVoidMethod( tlsSocket, setSoTimeout, (jint)timeoutMs );
		jmethodID startHandshake = env->GetMethodID( sslSockCls, "startHandshake", "()V" );
		env->CallVoidMethod( tlsSocket, startHandshake );
		if ( env->ExceptionCheck() )
		{
			outError = ConsumeJniException( env );
			break;
		}

		jobject inStream = env->CallObjectMethod( tlsSocket, getIn );
		jobject outStream = env->CallObjectMethod( tlsSocket, getOut );
		if ( env->ExceptionCheck() || !inStream || !outStream )
		{
			outError = ConsumeJniException( env );
			break;
		}

		m_pImpl->socketGlobal = env->NewGlobalRef( tlsSocket );
		m_pImpl->inGlobal = env->NewGlobalRef( inStream );
		m_pImpl->outGlobal = env->NewGlobalRef( outStream );
		m_pImpl->connected = true;

		// Send RFC 6455 HTTP Upgrade handshake.
		uint8_t nonce[16];
		for ( int i = 0; i < 16; ++i )
		{
			m_pImpl->maskSeed = m_pImpl->maskSeed * 1664525u + 1013904223u;
			nonce[i] = (uint8_t)( m_pImpl->maskSeed >> 24 );
		}
		std::string wsKey = Base64EncodeRaw( nonce, sizeof( nonce ) );
		std::string req =
			"GET " + path + " HTTP/1.1\r\n"
			"Host: " + host + ":" + std::to_string( port ) + "\r\n"
			"Upgrade: websocket\r\n"
			"Connection: Upgrade\r\n"
			"Sec-WebSocket-Key: " + wsKey + "\r\n"
			"Sec-WebSocket-Version: 13\r\n\r\n";

		if ( !m_pImpl->WriteAll( reinterpret_cast<const uint8_t *>( req.data() ), req.size(), outError ) )
			break;

		std::string hdrs;
		if ( !m_pImpl->ReadHttpHeaderBlock( hdrs, timeoutMs, outError ) )
			break;

		if ( hdrs.find( " 101 " ) == std::string::npos )
		{
			outError = "WebSocket upgrade rejected: " + hdrs.substr( 0, 80 );
			break;
		}

		ok = true;
	}
	while ( false );

	env->PopLocalFrame( nullptr );
	if ( !ok )
	{
		Close();
	}
	return ok;
#endif
}

bool CWebSocketClient::SendBinary( const uint8_t *data, size_t len, std::string &outError )
{
	return m_pImpl && m_pImpl->SendFrame( 0x02, data, len, outError );
}

bool CWebSocketClient::RecvBinary( std::vector<uint8_t> &outPayload, int timeoutMs, std::string &outError )
{
	outPayload.clear();
	if ( !m_pImpl || !m_pImpl->connected )
	{
		outError = "WebSocket not connected";
		return false;
	}

	std::vector<uint8_t> assembled;
	while ( true )
	{
		uint8_t hdr[2];
		if ( !m_pImpl->ReadExact( hdr, 2, timeoutMs, outError ) )
			return false;

		bool fin = ( hdr[0] & 0x80 ) != 0;
		uint8_t opcode = hdr[0] & 0x0F;
		bool masked = ( hdr[1] & 0x80 ) != 0;
		uint64_t payloadLen = hdr[1] & 0x7F;

		if ( payloadLen == 126 )
		{
			uint8_t ext[2];
			if ( !m_pImpl->ReadExact( ext, 2, timeoutMs, outError ) ) return false;
			payloadLen = ( (uint64_t)ext[0] << 8 ) | ext[1];
		}
		else if ( payloadLen == 127 )
		{
			uint8_t ext[8];
			if ( !m_pImpl->ReadExact( ext, 8, timeoutMs, outError ) ) return false;
			payloadLen = 0;
			for ( int i = 0; i < 8; ++i ) payloadLen = ( payloadLen << 8 ) | ext[i];
		}

		if ( payloadLen > 64ull * 1024ull * 1024ull )
		{
			outError = "WebSocket frame too large";
			return false;
		}

		uint8_t mask[4] = { 0, 0, 0, 0 };
		if ( masked )
		{
			if ( !m_pImpl->ReadExact( mask, 4, timeoutMs, outError ) ) return false;
		}

		std::vector<uint8_t> chunk( (size_t)payloadLen );
		if ( payloadLen > 0 )
		{
			if ( !m_pImpl->ReadExact( chunk.data(), (size_t)payloadLen, timeoutMs, outError ) ) return false;
			if ( masked )
			{
				for ( size_t i = 0; i < chunk.size(); ++i ) chunk[i] ^= mask[i & 3];
			}
		}

		if ( opcode == 0x08 ) // Close
		{
			outError = "WebSocket closed by remote";
			Close();
			return false;
		}
		if ( opcode == 0x09 ) // Ping -> send Pong
		{
			std::string ignoreErr;
			m_pImpl->SendFrame( 0x0A, chunk.data(), chunk.size(), ignoreErr );
			continue;
		}
		if ( opcode == 0x0A ) // Pong -> ignore
		{
			continue;
		}

		assembled.insert( assembled.end(), chunk.begin(), chunk.end() );
		if ( fin )
		{
			outPayload.swap( assembled );
			return true;
		}
	}
}

// ============================================================================
// Decompression helpers (Gzip, Zip, SteamPipe VZ-LZMA / PK-Zip)
// ============================================================================

static bool InflateWithWindowBits( const uint8_t *inData, size_t inLen, int windowBits,
	std::vector<uint8_t> &outData, std::string &outError )
{
	outData.clear();
	z_stream strm;
	memset( &strm, 0, sizeof( strm ) );
	strm.next_in = const_cast<Bytef *>( inData );
	strm.avail_in = (uInt)inLen;

	if ( inflateInit2( &strm, windowBits ) != Z_OK )
	{
		outError = "zlib inflateInit2 failed";
		return false;
	}

	uint8_t buf[32768];
	int ret = Z_OK;
	while ( ret != Z_STREAM_END )
	{
		strm.next_out = buf;
		strm.avail_out = sizeof( buf );
		ret = inflate( &strm, Z_NO_FLUSH );
		if ( ret != Z_OK && ret != Z_STREAM_END )
		{
			inflateEnd( &strm );
			outError = "zlib inflate error " + std::to_string( ret );
			return false;
		}
		size_t produced = sizeof( buf ) - strm.avail_out;
		if ( produced > 0 )
		{
			outData.insert( outData.end(), buf, buf + produced );
		}
		if ( ret == Z_OK && strm.avail_in == 0 && produced == 0 )
			break;
	}

	inflateEnd( &strm );
	return true;
}

bool DecompressGzip( const uint8_t *inData, size_t inLen, std::vector<uint8_t> &outData, std::string &outError )
{
	return InflateWithWindowBits( inData, inLen, 16 + MAX_WBITS, outData, outError );
}

bool ExtractZipFirstEntry( const uint8_t *zipData, size_t zipLen, std::vector<uint8_t> &outData, std::string &outError )
{
	outData.clear();
	if ( !zipData || zipLen < 30 || zipData[0] != 'P' || zipData[1] != 'K' || zipData[2] != 0x03 || zipData[3] != 0x04 )
	{
		outError = "Not a valid ZIP local file header";
		return false;
	}

	uint16_t flags = ReadLE16( zipData + 6 );
	uint16_t method = ReadLE16( zipData + 8 );
	uint32_t compSize = ReadLE32( zipData + 18 );
	uint32_t uncompSize = ReadLE32( zipData + 22 );
	uint16_t nameLen = ReadLE16( zipData + 26 );
	uint16_t extraLen = ReadLE16( zipData + 28 );

	size_t dataOffset = 30 + (size_t)nameLen + (size_t)extraLen;
	if ( dataOffset > zipLen )
	{
		outError = "Truncated ZIP entry header";
		return false;
	}

	// If data descriptor bit (bit 3) is set and compSize==0, pass remaining bytes to raw deflate.
	size_t availComp = ( compSize > 0 && dataOffset + compSize <= zipLen ) ? (size_t)compSize : ( zipLen - dataOffset );
	if ( ( flags & 0x08 ) == 0 && compSize > 0 && dataOffset + compSize > zipLen )
	{
		outError = "Truncated ZIP compressed data";
		return false;
	}

	if ( method == 0 ) // Stored
	{
		size_t copyLen = ( uncompSize > 0 && dataOffset + uncompSize <= zipLen ) ? (size_t)uncompSize : availComp;
		outData.assign( zipData + dataOffset, zipData + dataOffset + copyLen );
		return true;
	}
	if ( method == 8 ) // Deflate
	{
		return InflateWithWindowBits( zipData + dataOffset, availComp, -MAX_WBITS, outData, outError );
	}

	outError = "Unsupported ZIP compression method " + std::to_string( method );
	return false;
}

// Minimal C ABI declarations for bundled single-file Zstandard decoder (WorkshopZstdDec.c)
extern "C"
{
	typedef struct ZSTD_DStream_s ZSTD_DStream;
	typedef struct ZSTD_inBuffer_s
	{
		const void *src;
		size_t size;
		size_t pos;
	} ZSTD_inBuffer;
	typedef struct ZSTD_outBuffer_s
	{
		void *dst;
		size_t size;
		size_t pos;
	} ZSTD_outBuffer;

	ZSTD_DStream *ZSTD_createDStream( void );
	size_t ZSTD_freeDStream( ZSTD_DStream *zds );
	size_t ZSTD_initDStream( ZSTD_DStream *zds );
	size_t ZSTD_decompressStream( ZSTD_DStream *zds, ZSTD_outBuffer *output, ZSTD_inBuffer *input );
	unsigned ZSTD_isError( size_t code );
	const char *ZSTD_getErrorName( size_t code );
}

static bool DecompressZstdFrame(
	const uint8_t *src,
	size_t srcLen,
	uint32_t expectedUncompressedSize,
	std::vector<uint8_t> &outData,
	std::string &outError )
{
	outData.clear();
	if ( !src || srcLen < 4 )
	{
		outError = "Empty Zstd frame";
		return false;
	}

	ZSTD_DStream *dstream = ZSTD_createDStream();
	if ( !dstream )
	{
		outError = "ZSTD_createDStream failed";
		return false;
	}

	size_t initRet = ZSTD_initDStream( dstream );
	if ( ZSTD_isError( initRet ) )
	{
		outError = std::string( "ZSTD_initDStream failed: " ) + ZSTD_getErrorName( initRet );
		ZSTD_freeDStream( dstream );
		return false;
	}

	if ( expectedUncompressedSize > 0 && expectedUncompressedSize <= 64u * 1024u * 1024u )
	{
		outData.reserve( expectedUncompressedSize );
	}

	ZSTD_inBuffer inBuf = { src, srcLen, 0 };
	uint8_t tmp[65536];
	size_t ret = 1;
	while ( ret != 0 )
	{
		ZSTD_outBuffer outBuf = { tmp, sizeof( tmp ), 0 };
		size_t prevInPos = inBuf.pos;
		ret = ZSTD_decompressStream( dstream, &outBuf, &inBuf );
		if ( ZSTD_isError( ret ) )
		{
			outError = std::string( "Zstd decompress failed: " ) + ZSTD_getErrorName( ret );
			ZSTD_freeDStream( dstream );
			outData.clear();
			return false;
		}
		if ( outBuf.pos > 0 )
		{
			outData.insert( outData.end(), tmp, tmp + outBuf.pos );
		}
		if ( ret != 0 && inBuf.pos == prevInPos && outBuf.pos == 0 )
		{
			outError = "Truncated Zstd frame";
			ZSTD_freeDStream( dstream );
			outData.clear();
			return false;
		}
	}

	ZSTD_freeDStream( dstream );
	return true;
}

bool DecompressSteamChunk( const uint8_t *chunkData, size_t chunkLen, uint32_t expectedUncompressedSize,
	std::vector<uint8_t> &outData, std::string &outError )
{
	outData.clear();
	if ( !chunkData || chunkLen < 4 )
	{
		outError = "Empty Steam chunk";
		return false;
	}

	// Format 1: PK\x03\x04 (ZIP)
	if ( chunkData[0] == 'P' && chunkData[1] == 'K' && chunkData[2] == 0x03 && chunkData[3] == 0x04 )
	{
		return ExtractZipFirstEntry( chunkData, chunkLen, outData, outError );
	}

	// Format 2: VZ (Valve LZMA)
	// Header: 'V' 'Z' [version=1B] [timestamp/crc=4B] [lzma_props=5B] [lzma_stream...] [crc32=4B] [uncomp_size=4B] 'z' 'v'
	if ( chunkData[0] == 'V' && chunkData[1] == 'Z' )
	{
		if ( chunkLen < 22 || chunkData[chunkLen - 2] != 'z' || chunkData[chunkLen - 1] != 'v' )
		{
			outError = "Malformed VZ LZMA chunk";
			return false;
		}
		uint32_t footerSize = ReadLE32( chunkData + chunkLen - 6 );
		uint32_t actualSize = ( footerSize > 0 ) ? footerSize : expectedUncompressedSize;
		size_t lzmaPayloadOffset = 12; // 2 ('VZ') + 1 (ver) + 4 (crc) + 5 (props)
		size_t lzmaPayloadLen = chunkLen - lzmaPayloadOffset - 10;

		// Build Source Engine lzma_header_t so we can reuse tier1's CLZMA::Uncompress directly.
		std::vector<uint8_t> wrapped( sizeof( lzma_header_t ) + lzmaPayloadLen );
		lzma_header_t hdr;
		hdr.id = LZMA_ID;
		hdr.actualSize = actualSize;
		hdr.lzmaSize = (uint32_t)lzmaPayloadLen;
		memcpy( hdr.properties, chunkData + 7, 5 );
		memcpy( wrapped.data(), &hdr, sizeof( hdr ) );
		memcpy( wrapped.data() + sizeof( hdr ), chunkData + lzmaPayloadOffset, lzmaPayloadLen );

		outData.resize( actualSize );
		unsigned int decoded = CLZMA::Uncompress( wrapped.data(), outData.data() );
		if ( decoded == 0 && actualSize > 0 )
		{
			outError = "CLZMA::Uncompress failed on VZ chunk";
			return false;
		}
		outData.resize( decoded );
		return true;
	}

	// Format 3: VSZa (Valve Zstd)
	// Header: 'V' 'S' 'Z' 'a' [crc32=4B] [standard Zstd frame starting with 0x28 0xB5 0x2F 0xFD...] [Valve footer]
	if ( chunkData[0] == 'V' && chunkData[1] == 'S' && chunkData[2] == 'Z' && chunkData[3] == 'a' )
	{
		if ( chunkLen < 16 )
		{
			outError = "Malformed VSZa Zstd chunk (too small)";
			return false;
		}
		size_t zstdOffset = 8;
		if ( !( chunkLen >= 12 && chunkData[8] == 0x28 && chunkData[9] == 0xB5 && chunkData[10] == 0x2F && chunkData[11] == 0xFD ) )
		{
			bool found = false;
			size_t scanLimit = ( chunkLen > 36 ) ? 32 : ( chunkLen - 4 );
			for ( size_t off = 4; off <= scanLimit; ++off )
			{
				if ( chunkData[off] == 0x28 && chunkData[off + 1] == 0xB5 &&
					 chunkData[off + 2] == 0x2F && chunkData[off + 3] == 0xFD )
				{
					zstdOffset = off;
					found = true;
					break;
				}
			}
			if ( !found )
			{
				outError = "VSZa chunk missing Zstd frame magic";
				return false;
			}
		}
		return DecompressZstdFrame( chunkData + zstdOffset, chunkLen - zstdOffset, expectedUncompressedSize, outData, outError );
	}

	// Format 4: Raw standard Zstd frame (magic 0x28 0xB5 0x2F 0xFD)
	if ( chunkData[0] == 0x28 && chunkData[1] == 0xB5 && chunkData[2] == 0x2F && chunkData[3] == 0xFD )
	{
		return DecompressZstdFrame( chunkData, chunkLen, expectedUncompressedSize, outData, outError );
	}

	// Fallback: uncompressed chunk matching expected size
	if ( expectedUncompressedSize > 0 && chunkLen == expectedUncompressedSize )
	{
		outData.assign( chunkData, chunkData + chunkLen );
		return true;
	}

	outError = "Unknown Steam chunk header";
	return false;
}

// ============================================================================
// Compact ISO/IEC 18004 QR Code Generator (Versions 1..10, Byte mode, ECC-L)
// ============================================================================

namespace QrGen
{

struct VersionInfo
{
	int version;
	int size;
	int totalCodewords;
	int ecPerBlock;
	int numBlocks;
	int dataCodewords;
};

// Standard ISO/IEC 18004 ECC-L tables for versions 1..10 (up to 271 bytes,
// plenty for Steam's ~55-char QR login URLs like https://s.team/q/1/1234567890).
static const VersionInfo kVersions[] = {
	{ 1, 21,  26,  7, 1,  19 },
	{ 2, 25,  44, 10, 1,  34 },
	{ 3, 29,  70, 15, 1,  55 },
	{ 4, 33, 100, 20, 1,  80 },
	{ 5, 37, 134, 26, 1, 108 },
	{ 6, 41, 172, 18, 2, 136 },
	{ 7, 45, 196, 20, 2, 156 },
	{ 8, 49, 242, 24, 2, 194 },
	{ 9, 53, 292, 30, 2, 232 },
	{10, 57, 346, 18, 4, 274 },
};

static uint8_t GfMul( uint8_t x, uint8_t y )
{
	int z = 0;
	for ( int i = 7; i >= 0; --i )
	{
		z = ( z << 1 ) ^ ( ( z >> 7 ) * 0x11D );
		z ^= ( ( y >> i ) & 1 ) * x;
	}
	return (uint8_t)z;
}

static void ComputeReedSolomon( const uint8_t *data, size_t dataLen, int ecLen, std::vector<uint8_t> &outEc )
{
	std::vector<uint8_t> gen( ecLen, 0 );
	gen[ecLen - 1] = 1;
	uint8_t root = 1;
	for ( int i = 0; i < ecLen; ++i )
	{
		for ( int j = 0; j < ecLen; ++j )
		{
			gen[j] = GfMul( gen[j], root );
			if ( j + 1 < ecLen ) gen[j] ^= gen[j + 1];
		}
		root = GfMul( root, 2 );
	}

	outEc.assign( ecLen, 0 );
	for ( size_t i = 0; i < dataLen; ++i )
	{
		uint8_t factor = data[i] ^ outEc[0];
		memmove( outEc.data(), outEc.data() + 1, ecLen - 1 );
		outEc[ecLen - 1] = 0;
		for ( int j = 0; j < ecLen; ++j )
		{
			outEc[j] ^= GfMul( gen[j], factor );
		}
	}
}

static void AppendBits( std::vector<uint8_t> &bits, uint32_t val, int count )
{
	for ( int i = count - 1; i >= 0; --i )
	{
		bits.push_back( (uint8_t)( ( val >> i ) & 1 ) );
	}
}

static std::vector<int> AlignmentPositions( int ver )
{
	if ( ver == 1 ) return {};
	int numAlign = ver / 7 + 2;
	int step = ( ver == 32 ) ? 26 : ( ( ver * 4 + numAlign * 2 + 1 ) / ( numAlign * 2 - 2 ) * 2 );
	std::vector<int> res;
	res.push_back( 6 );
	for ( int pos = ver * 4 + 10; (int)res.size() < numAlign; pos -= step )
	{
		res.insert( res.begin() + 1, pos );
	}
	return res;
}

static bool Encode( const std::string &text, std::vector<uint8_t> &outModules, int &outSize )
{
	const VersionInfo *vi = nullptr;
	for ( const auto &v : kVersions )
	{
		int charCountBits = ( v.version <= 9 ) ? 8 : 16;
		int neededBits = 4 + charCountBits + (int)text.size() * 8;
		if ( neededBits <= v.dataCodewords * 8 )
		{
			vi = &v;
			break;
		}
	}
	if ( !vi )
		return false;

	// 1. Build data bit stream (Byte mode = 0100)
	std::vector<uint8_t> bits;
	AppendBits( bits, 0x4, 4 );
	AppendBits( bits, (uint32_t)text.size(), ( vi->version <= 9 ) ? 8 : 16 );
	for ( unsigned char ch : text )
	{
		AppendBits( bits, ch, 8 );
	}
	int maxBits = vi->dataCodewords * 8;
	int term = std::min( 4, maxBits - (int)bits.size() );
	AppendBits( bits, 0, term );
	while ( ( bits.size() % 8 ) != 0 ) bits.push_back( 0 );

	std::vector<uint8_t> dataCw;
	dataCw.reserve( vi->dataCodewords );
	for ( size_t i = 0; i < bits.size(); i += 8 )
	{
		uint8_t b = 0;
		for ( int j = 0; j < 8; ++j ) b = (uint8_t)( ( b << 1 ) | bits[i + j] );
		dataCw.push_back( b );
	}
	static const uint8_t kPad[2] = { 0xEC, 0x11 };
	int padIdx = 0;
	while ( (int)dataCw.size() < vi->dataCodewords )
	{
		dataCw.push_back( kPad[padIdx++ & 1] );
	}

	// 2. Split into blocks, compute RS ECC, and interleave
	int shortBlocks = vi->numBlocks - ( vi->totalCodewords % vi->numBlocks );
	int shortBlockDataLen = vi->dataCodewords / vi->numBlocks;
	std::vector<std::vector<uint8_t>> dataBlocks( vi->numBlocks );
	std::vector<std::vector<uint8_t>> ecBlocks( vi->numBlocks );

	size_t off = 0;
	for ( int b = 0; b < vi->numBlocks; ++b )
	{
		int len = shortBlockDataLen + ( b >= shortBlocks ? 1 : 0 );
		dataBlocks[b].assign( dataCw.begin() + off, dataCw.begin() + off + len );
		off += len;
		ComputeReedSolomon( dataBlocks[b].data(), dataBlocks[b].size(), vi->ecPerBlock, ecBlocks[b] );
	}

	std::vector<uint8_t> allCw;
	allCw.reserve( vi->totalCodewords );
	for ( int i = 0; i <= shortBlockDataLen; ++i )
	{
		for ( int b = 0; b < vi->numBlocks; ++b )
		{
			if ( i < (int)dataBlocks[b].size() ) allCw.push_back( dataBlocks[b][i] );
		}
	}
	for ( int i = 0; i < vi->ecPerBlock; ++i )
	{
		for ( int b = 0; b < vi->numBlocks; ++b ) allCw.push_back( ecBlocks[b][i] );
	}

	// 3. Place function patterns on matrix
	int sz = vi->size;
	outSize = sz;
	outModules.assign( sz * sz, 0 );
	std::vector<uint8_t> isFunc( sz * sz, 0 );

	auto SetFunc = [&]( int x, int y, bool dark )
	{
		if ( x >= 0 && y >= 0 && x < sz && y < sz )
		{
			outModules[y * sz + x] = dark ? 1 : 0;
			isFunc[y * sz + x] = 1;
		}
	};

	auto DrawFinder = [&]( int cx, int cy )
	{
		for ( int dy = -4; dy <= 4; ++dy )
		{
			for ( int dx = -4; dx <= 4; ++dx )
			{
				int dist = std::max( abs( dx ), abs( dy ) );
				bool dark = ( dist != 2 && dist != 4 );
				SetFunc( cx + dx, cy + dy, dark );
			}
		}
	};

	// Timing patterns
	for ( int i = 0; i < sz; ++i )
	{
		SetFunc( 6, i, ( i % 2 ) == 0 );
		SetFunc( i, 6, ( i % 2 ) == 0 );
	}
	// Finders
	DrawFinder( 3, 3 );
	DrawFinder( sz - 4, 3 );
	DrawFinder( 3, sz - 4 );

	// Alignment patterns
	std::vector<int> align = AlignmentPositions( vi->version );
	for ( size_t i = 0; i < align.size(); ++i )
	{
		for ( size_t j = 0; j < align.size(); ++j )
		{
			bool skip = ( i == 0 && j == 0 ) ||
				( i == 0 && j + 1 == align.size() ) ||
				( i + 1 == align.size() && j == 0 );
			if ( skip ) continue;
			for ( int dy = -2; dy <= 2; ++dy )
			{
				for ( int dx = -2; dx <= 2; ++dx )
				{
					int d = std::max( abs( dx ), abs( dy ) );
					SetFunc( align[i] + dx, align[j] + dy, d != 1 );
				}
			}
		}
	}

	// Reserve format info areas + dark module
	for ( int i = 0; i <= 5; ++i ) SetFunc( 8, i, false );
	SetFunc( 8, 7, false );
	SetFunc( 8, 8, false );
	SetFunc( 7, 8, false );
	for ( int i = 9; i < 15; ++i ) SetFunc( 14 - i, 8, false );
	for ( int i = 0; i < 8; ++i ) SetFunc( sz - 1 - i, 8, false );
	for ( int i = 8; i < 15; ++i ) SetFunc( 8, sz - 15 + i, false );
	SetFunc( 8, sz - 8, true );

	// Version info for version >= 7
	if ( vi->version >= 7 )
	{
		int rem = vi->version;
		for ( int i = 0; i < 12; ++i ) rem = ( rem << 1 ) ^ ( ( rem >> 11 ) * 0x1F25 );
		uint32_t vbits = ( (uint32_t)vi->version << 12 ) | (uint32_t)rem;
		for ( int i = 0; i < 18; ++i )
		{
			bool bit = ( ( vbits >> i ) & 1 ) != 0;
			int a = sz - 11 + ( i % 3 );
			int b = i / 3;
			SetFunc( a, b, bit );
			SetFunc( b, a, bit );
		}
	}

	// 4. Zigzag data placement
	size_t bitIdx = 0;
	for ( int right = sz - 1; right >= 1; right -= 2 )
	{
		if ( right == 6 ) right = 5;
		for ( int vert = 0; vert < sz; ++vert )
		{
			for ( int j = 0; j < 2; ++j )
			{
				int x = right - j;
				bool upward = ( ( right + 1 ) & 2 ) == 0;
				int y = upward ? ( sz - 1 - vert ) : vert;
				if ( !isFunc[y * sz + x] && bitIdx < allCw.size() * 8 )
				{
					bool bit = ( ( allCw[bitIdx >> 3] >> ( 7 - ( bitIdx & 7 ) ) ) & 1 ) != 0;
					outModules[y * sz + x] = bit ? 1 : 0;
					++bitIdx;
				}
			}
		}
	}

	// 5. Apply mask 0 ((x + y) % 2 == 0) and write format bits (ECC-L = 01, mask = 000)
	const int kMask = 0;
	for ( int y = 0; y < sz; ++y )
	{
		for ( int x = 0; x < sz; ++x )
		{
			if ( !isFunc[y * sz + x] && ( ( x + y ) % 2 ) == 0 )
			{
				outModules[y * sz + x] ^= 1;
			}
		}
	}

	int fmtData = ( 1 << 3 ) | kMask; // ECC-L = 01
	int rem = fmtData;
	for ( int i = 0; i < 10; ++i ) rem = ( rem << 1 ) ^ ( ( rem >> 9 ) * 0x537 );
	int fmtBits = ( ( fmtData << 10 ) | rem ) ^ 0x5412;

	for ( int i = 0; i <= 5; ++i ) outModules[i * sz + 8] = ( fmtBits >> i ) & 1;
	outModules[7 * sz + 8] = ( fmtBits >> 6 ) & 1;
	outModules[8 * sz + 8] = ( fmtBits >> 7 ) & 1;
	outModules[8 * sz + 7] = ( fmtBits >> 8 ) & 1;
	for ( int i = 9; i < 15; ++i ) outModules[8 * sz + ( 14 - i )] = ( fmtBits >> i ) & 1;
	for ( int i = 0; i < 8; ++i ) outModules[8 * sz + ( sz - 1 - i )] = ( fmtBits >> i ) & 1;
	for ( int i = 8; i < 15; ++i ) outModules[( sz - 15 + i ) * sz + 8] = ( fmtBits >> i ) & 1;
	outModules[( sz - 8 ) * sz + 8] = 1;

	return true;
}

} // namespace QrGen

bool GenerateQrCodeRGBA( const std::string &text, int pixelScale, int quietModules,
	std::vector<uint8_t> &outRgba, int &outWidth, int &outHeight )
{
	std::vector<uint8_t> mods;
	int sz = 0;
	if ( !QrGen::Encode( text, mods, sz ) || sz <= 0 )
		return false;

	if ( pixelScale < 1 ) pixelScale = 4;
	if ( quietModules < 2 ) quietModules = 2;

	int totalMods = sz + quietModules * 2;
	outWidth = totalMods * pixelScale;
	outHeight = totalMods * pixelScale;
	outRgba.assign( (size_t)outWidth * (size_t)outHeight * 4, 255 ); // white opaque background

	for ( int my = 0; my < sz; ++my )
	{
		for ( int mx = 0; mx < sz; ++mx )
		{
			if ( !mods[my * sz + mx] )
				continue;
			int px0 = ( mx + quietModules ) * pixelScale;
			int py0 = ( my + quietModules ) * pixelScale;
			for ( int dy = 0; dy < pixelScale; ++dy )
			{
				uint8_t *row = &outRgba[( (size_t)( py0 + dy ) * (size_t)outWidth + (size_t)px0 ) * 4];
				for ( int dx = 0; dx < pixelScale; ++dx )
				{
					row[dx * 4 + 0] = 16;
					row[dx * 4 + 1] = 16;
					row[dx * 4 + 2] = 16;
					row[dx * 4 + 3] = 255;
				}
			}
		}
	}
	return true;
}

bool DecodeImageRGBA( const uint8_t *imgBytes, size_t imgLen,
	std::vector<uint8_t> &outRgba, int &outWidth, int &outHeight )
{
	outRgba.clear();
	outWidth = 0;
	outHeight = 0;
	if ( !imgBytes || imgLen == 0 )
		return false;

	int w = 0, h = 0, comp = 0;
	unsigned char *pixels = stbi_load_from_memory( imgBytes, (int)imgLen, &w, &h, &comp, 4 );
	if ( !pixels || w <= 0 || h <= 0 )
	{
		if ( pixels ) stbi_image_free( pixels );
		return false;
	}

	// Clamp very large Workshop images to max 1024px on the longest edge using
	// bilinear resampling so DXVK procedural textures never exceed GPU bounds
	// or fall back to missing-texture purple checkerboards.
	const int kMaxDim = 1024;
	if ( w > kMaxDim || h > kMaxDim )
	{
		double scale = ( w >= h ) ? ( (double)kMaxDim / (double)w ) : ( (double)kMaxDim / (double)h );
		int nw = std::max( 1, (int)( w * scale + 0.5 ) );
		int nh = std::max( 1, (int)( h * scale + 0.5 ) );
		outRgba.resize( (size_t)nw * (size_t)nh * 4 );

		for ( int y = 0; y < nh; ++y )
		{
			double sy = ( (double)y + 0.5 ) * (double)h / (double)nh - 0.5;
			int y0 = std::max( 0, std::min( h - 1, (int)floor( sy ) ) );
			int y1 = std::min( h - 1, y0 + 1 );
			double fy = std::max( 0.0, std::min( 1.0, sy - y0 ) );

			for ( int x = 0; x < nw; ++x )
			{
				double sx = ( (double)x + 0.5 ) * (double)w / (double)nw - 0.5;
				int x0 = std::max( 0, std::min( w - 1, (int)floor( sx ) ) );
				int x1 = std::min( w - 1, x0 + 1 );
				double fx = std::max( 0.0, std::min( 1.0, sx - x0 ) );

				const uint8_t *p00 = pixels + ( (size_t)y0 * (size_t)w + (size_t)x0 ) * 4;
				const uint8_t *p10 = pixels + ( (size_t)y0 * (size_t)w + (size_t)x1 ) * 4;
				const uint8_t *p01 = pixels + ( (size_t)y1 * (size_t)w + (size_t)x0 ) * 4;
				const uint8_t *p11 = pixels + ( (size_t)y1 * (size_t)w + (size_t)x1 ) * 4;

				uint8_t *dst = outRgba.data() + ( (size_t)y * (size_t)nw + (size_t)x ) * 4;
				for ( int c = 0; c < 4; ++c )
				{
					double top = p00[c] * ( 1.0 - fx ) + p10[c] * fx;
					double bot = p01[c] * ( 1.0 - fx ) + p11[c] * fx;
					double val = top * ( 1.0 - fy ) + bot * fy;
					dst[c] = (uint8_t)std::max( 0, std::min( 255, (int)( val + 0.5 ) ) );
				}
			}
		}

		outWidth = nw;
		outHeight = nh;
	}
	else
	{
		outWidth = w;
		outHeight = h;
		outRgba.assign( pixels, pixels + (size_t)w * (size_t)h * 4 );
	}

	stbi_image_free( pixels );
	return true;
}

} // namespace WorkshopJni
