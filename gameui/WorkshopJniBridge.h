//========= Half-Life 2 20th Anniversary Workshop (Android JNI Bridge) =======//
//
// Purpose: Provides HTTPS, TLS sockets, RFC 6455 WebSocket, RSA/AES crypto,
//          SteamPipe chunk decompression (Zip/LZMA), and QR code generation
//          for the in-game GameUI Workshop without extra native SSL .so deps.
//
//=============================================================================

#ifndef GAMEUI_WORKSHOP_JNI_BRIDGE_H
#define GAMEUI_WORKSHOP_JNI_BRIDGE_H
#ifdef _WIN32
#pragma once
#endif

#include <stdint.h>
#include <stddef.h>
#include <string>
#include <vector>
#include <utility>
#include <functional>

namespace WorkshopJni
{

// Must be called once on the main SDL/Android thread during CGameUI::Initialize().
void InitFromCurrentThread();
bool IsAvailable();

struct HttpProxyConfig
{
	std::string host;
	int port = 0;

	bool IsEnabled() const { return !host.empty() && port > 0 && port <= 65535; }
};

struct HttpResponse
{
	int statusCode = 0;
	std::string error;
	std::vector<uint8_t> body;
};

using HttpProgressFn = std::function<bool( uint64_t bytesDone, uint64_t totalBytes )>;

// Performs a blocking HTTP/HTTPS request via Android's HttpURLConnection.
// Safe to call from any background std::thread.
bool HttpRequest(
	const std::string &method,
	const std::string &url,
	const std::vector<std::pair<std::string, std::string>> &headers,
	const uint8_t *bodyData,
	size_t bodySize,
	const HttpProxyConfig &proxy,
	HttpResponse &outResp,
	HttpProgressFn progressCb = nullptr,
	int timeoutMs = 20000 );

// Encrypts plaintext using RSA/ECB/PKCS1Padding given hex modulus & exponent.
bool RsaEncryptPkcs1(
	const std::string &modulusHex,
	const std::string &exponentHex,
	const std::string &plaintext,
	std::vector<uint8_t> &outCiphertext,
	std::string &outError );

// Decrypts a single 16-byte block with AES-256-ECB (NoPadding).
bool Aes256EcbDecryptBlock(
	const uint8_t key32[32],
	const uint8_t inBlock[16],
	uint8_t outBlock[16],
	std::string &outError );

// Decrypts ciphertext with AES-256-CBC (PKCS5Padding).
bool Aes256CbcDecrypt(
	const uint8_t key32[32],
	const uint8_t iv16[16],
	const uint8_t *ciphertext,
	size_t ciphertextLen,
	std::vector<uint8_t> &outPlaintext,
	std::string &outError );

// Valve SteamPipe SymmetricDecrypt:
//   iv = AES-256-ECB-Decrypt(key, input[0..15])
//   out = AES-256-CBC-Decrypt(key, iv, input[16..end], PKCS7)
bool SteamSymmetricDecrypt(
	const uint8_t key32[32],
	const uint8_t *input,
	size_t inputLen,
	std::vector<uint8_t> &outPlaintext,
	std::string &outError );

// Minimal RFC 6455 WebSocket over TLS (wss://) backed by Android SSLSocket.
class CWebSocketClient
{
public:
	CWebSocketClient();
	~CWebSocketClient();

	bool Connect( const std::string &host, int port, const std::string &path,
		const HttpProxyConfig &proxy, int timeoutMs, std::string &outError );
	bool SendBinary( const uint8_t *data, size_t len, std::string &outError );
	bool RecvBinary( std::vector<uint8_t> &outPayload, int timeoutMs, std::string &outError );
	void Close();
	bool IsConnected() const;

private:
	struct Impl;
	Impl *m_pImpl;
};

// Decompression helpers (zlib + Source Engine CLZMA).
bool DecompressGzip( const uint8_t *inData, size_t inLen, std::vector<uint8_t> &outData, std::string &outError );
bool ExtractZipFirstEntry( const uint8_t *zipData, size_t zipLen, std::vector<uint8_t> &outData, std::string &outError );
bool DecompressSteamChunk( const uint8_t *chunkData, size_t chunkLen, uint32_t expectedUncompressedSize,
	std::vector<uint8_t> &outData, std::string &outError );

// Generates a crisp scannable RGBA QR code (ISO/IEC 18004 Byte mode, ECC-L)
// suitable for ISurface::DrawSetTextureRGBA().
bool GenerateQrCodeRGBA( const std::string &text, int pixelScale, int quietModules,
	std::vector<uint8_t> &outRgba, int &outWidth, int &outHeight );

// Decodes PNG/JPEG/BMP/TGA bytes into RGBA via stb_image.
bool DecodeImageRGBA( const uint8_t *imgBytes, size_t imgLen,
	std::vector<uint8_t> &outRgba, int &outWidth, int &outHeight );

} // namespace WorkshopJni

#endif // GAMEUI_WORKSHOP_JNI_BRIDGE_H
