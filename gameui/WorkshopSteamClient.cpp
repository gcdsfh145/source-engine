//========= Half-Life 2 20th Anniversary Workshop (Steam Protocol Client) ====//
//
// Purpose: Self-contained Steam Web API, IAuthenticationService, JSON/Protobuf
//          codecs, Steam CM WebSocket client, and SteamPipe UGC downloader.
//
//=============================================================================

#include "WorkshopSteamClient.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>
#include <errno.h>
#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace WorkshopSteam
{

namespace
{

// ============================================================================
// Minimal Utilities: URL encode, Base64, Hex, Directory creation
// ============================================================================

static std::string UrlEncode( const std::string &s )
{
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve( s.size() * 2 );
	for ( unsigned char c : s )
	{
		if ( isalnum( c ) || c == '-' || c == '_' || c == '.' || c == '~' )
		{
			out.push_back( (char)c );
		}
		else
		{
			out.push_back( '%' );
			out.push_back( kHex[( c >> 4 ) & 0xF] );
			out.push_back( kHex[c & 0xF] );
		}
	}
	return out;
}

static std::string Base64Encode( const uint8_t *data, size_t len )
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

static bool Base64Decode( const std::string &in, std::vector<uint8_t> &out )
{
	out.clear();
	auto DecodeChar = []( unsigned char c ) -> int
	{
		if ( c >= 'A' && c <= 'Z' ) return c - 'A';
		if ( c >= 'a' && c <= 'z' ) return c - 'a' + 26;
		if ( c >= '0' && c <= '9' ) return c - '0' + 52;
		if ( c == '+' || c == '-' ) return 62;
		if ( c == '/' || c == '_' ) return 63;
		return -1;
	};

	uint32_t val = 0;
	int valb = -8;
	for ( unsigned char c : in )
	{
		if ( c == '=' || isspace( c ) ) continue;
		int d = DecodeChar( c );
		if ( d < 0 ) continue;
		val = ( val << 6 ) | (uint32_t)d;
		valb += 6;
		if ( valb >= 0 )
		{
			out.push_back( (uint8_t)( ( val >> valb ) & 0xFF ) );
			valb -= 8;
		}
	}
	return true;
}

static std::string ToHexLower( const uint8_t *data, size_t len )
{
	static const char kHex[] = "0123456789abcdef";
	std::string out;
	out.reserve( len * 2 );
	for ( size_t i = 0; i < len; ++i )
	{
		out.push_back( kHex[( data[i] >> 4 ) & 0xF] );
		out.push_back( kHex[data[i] & 0xF] );
	}
	return out;
}

static bool FromHex( const std::string &hex, uint8_t *outBuf, size_t expectedBytes )
{
	if ( hex.size() != expectedBytes * 2 ) return false;
	auto Nibble = []( char c ) -> int
	{
		if ( c >= '0' && c <= '9' ) return c - '0';
		if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
		if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
		return -1;
	};
	for ( size_t i = 0; i < expectedBytes; ++i )
	{
		int hi = Nibble( hex[i * 2] );
		int lo = Nibble( hex[i * 2 + 1] );
		if ( hi < 0 || lo < 0 ) return false;
		outBuf[i] = (uint8_t)( ( hi << 4 ) | lo );
	}
	return true;
}

static uint64_t ParseU64( const std::string &s )
{
	if ( s.empty() ) return 0;
	return strtoull( s.c_str(), nullptr, 10 );
}

static uint32_t ReadLE32( const uint8_t *p )
{
	return (uint32_t)p[0] | ( (uint32_t)p[1] << 8 ) | ( (uint32_t)p[2] << 16 ) | ( (uint32_t)p[3] << 24 );
}

static void WriteLE32( std::vector<uint8_t> &buf, uint32_t v )
{
	buf.push_back( (uint8_t)( v & 0xFF ) );
	buf.push_back( (uint8_t)( ( v >> 8 ) & 0xFF ) );
	buf.push_back( (uint8_t)( ( v >> 16 ) & 0xFF ) );
	buf.push_back( (uint8_t)( ( v >> 24 ) & 0xFF ) );
}

static bool MakeDirsRecursive( const std::string &dirPath )
{
	if ( dirPath.empty() ) return false;
	std::string cur;
	for ( size_t i = 0; i < dirPath.size(); ++i )
	{
		char c = dirPath[i];
		cur.push_back( c );
		if ( c == '/' && cur.size() > 1 )
		{
			mkdir( cur.c_str(), 0755 );
		}
	}
	mkdir( cur.c_str(), 0755 );
	struct stat st;
	return stat( cur.c_str(), &st ) == 0 && S_ISDIR( st.st_mode );
}

static std::string SanitizeRelativePath( const std::string &raw )
{
	std::string p = raw;
	for ( char &c : p )
	{
		if ( c == '\\' ) c = '/';
	}
	std::vector<std::string> parts;
	size_t start = 0;
	while ( start < p.size() )
	{
		size_t slash = p.find( '/', start );
		if ( slash == std::string::npos ) slash = p.size();
		std::string seg = p.substr( start, slash - start );
		if ( !seg.empty() && seg != "." && seg != ".." )
		{
			parts.push_back( seg );
		}
		start = slash + 1;
	}
	std::string out;
	for ( size_t i = 0; i < parts.size(); ++i )
	{
		if ( i > 0 ) out.push_back( '/' );
		out += parts[i];
	}
	return out;
}

// ============================================================================
// Minimal Self-Contained JSON Parser
// ============================================================================

struct JsonValue
{
	enum Type { kNull, kBool, kNumber, kString, kArray, kObject };
	Type type = kNull;
	bool boolVal = false;
	double numVal = 0.0;
	std::string strVal;
	std::vector<JsonValue> arrVal;
	std::map<std::string, JsonValue> objVal;

	const JsonValue *Get( const std::string &key ) const
	{
		if ( type != kObject ) return nullptr;
		auto it = objVal.find( key );
		return ( it != objVal.end() ) ? &it->second : nullptr;
	}

	std::string AsString( const std::string &def = "" ) const
	{
		if ( type == kString ) return strVal;
		if ( type == kNumber )
		{
			char buf[64];
			snprintf( buf, sizeof( buf ), "%.0f", numVal );
			return buf;
		}
		if ( type == kBool ) return boolVal ? "true" : "false";
		return def;
	}

	uint64_t AsU64( uint64_t def = 0 ) const
	{
		if ( type == kNumber ) return ( numVal >= 0.0 ) ? (uint64_t)numVal : def;
		if ( type == kString ) return ParseU64( strVal );
		return def;
	}

	int64_t AsI64( int64_t def = 0 ) const
	{
		if ( type == kNumber ) return (int64_t)numVal;
		if ( type == kString && !strVal.empty() ) return strtoll( strVal.c_str(), nullptr, 10 );
		return def;
	}

	bool AsBool( bool def = false ) const
	{
		if ( type == kBool ) return boolVal;
		if ( type == kNumber ) return numVal != 0.0;
		if ( type == kString ) return strVal == "true" || strVal == "1";
		return def;
	}
};

class JsonParser
{
public:
	JsonParser( const char *data, size_t len ) : m_data( data ), m_len( len ), m_pos( 0 ) {}

	bool Parse( JsonValue &out )
	{
		SkipWs();
		return ParseValue( out );
	}

private:
	const char *m_data;
	size_t m_len;
	size_t m_pos;

	void SkipWs()
	{
		while ( m_pos < m_len && ( m_data[m_pos] == ' ' || m_data[m_pos] == '\t' || m_data[m_pos] == '\r' || m_data[m_pos] == '\n' ) )
			++m_pos;
	}

	bool ParseValue( JsonValue &out )
	{
		SkipWs();
		if ( m_pos >= m_len ) return false;
		char c = m_data[m_pos];
		if ( c == '{' ) return ParseObject( out );
		if ( c == '[' ) return ParseArray( out );
		if ( c == '"' )
		{
			out.type = JsonValue::kString;
			return ParseString( out.strVal );
		}
		if ( c == 't' && m_pos + 4 <= m_len && memcmp( m_data + m_pos, "true", 4 ) == 0 )
		{
			m_pos += 4;
			out.type = JsonValue::kBool;
			out.boolVal = true;
			return true;
		}
		if ( c == 'f' && m_pos + 5 <= m_len && memcmp( m_data + m_pos, "false", 5 ) == 0 )
		{
			m_pos += 5;
			out.type = JsonValue::kBool;
			out.boolVal = false;
			return true;
		}
		if ( c == 'n' && m_pos + 4 <= m_len && memcmp( m_data + m_pos, "null", 4 ) == 0 )
		{
			m_pos += 4;
			out.type = JsonValue::kNull;
			return true;
		}
		if ( c == '-' || isdigit( (unsigned char)c ) )
		{
			return ParseNumber( out );
		}
		return false;
	}

	static void AppendUtf8( std::string &dst, uint32_t cp )
	{
		if ( cp <= 0x7F )
		{
			dst.push_back( (char)cp );
		}
		else if ( cp <= 0x7FF )
		{
			dst.push_back( (char)( 0xC0 | ( cp >> 6 ) ) );
			dst.push_back( (char)( 0x80 | ( cp & 0x3F ) ) );
		}
		else if ( cp <= 0xFFFF )
		{
			dst.push_back( (char)( 0xE0 | ( cp >> 12 ) ) );
			dst.push_back( (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
			dst.push_back( (char)( 0x80 | ( cp & 0x3F ) ) );
		}
		else
		{
			dst.push_back( (char)( 0xF0 | ( cp >> 18 ) ) );
			dst.push_back( (char)( 0x80 | ( ( cp >> 12 ) & 0x3F ) ) );
			dst.push_back( (char)( 0x80 | ( ( cp >> 6 ) & 0x3F ) ) );
			dst.push_back( (char)( 0x80 | ( cp & 0x3F ) ) );
		}
	}

	bool ParseString( std::string &out )
	{
		out.clear();
		if ( m_pos >= m_len || m_data[m_pos] != '"' ) return false;
		++m_pos;
		while ( m_pos < m_len )
		{
			char c = m_data[m_pos++];
			if ( c == '"' ) return true;
			if ( c == '\\' )
			{
				if ( m_pos >= m_len ) return false;
				char e = m_data[m_pos++];
				switch ( e )
				{
					case '"': out.push_back( '"' ); break;
					case '\\': out.push_back( '\\' ); break;
					case '/': out.push_back( '/' ); break;
					case 'b': out.push_back( '\b' ); break;
					case 'f': out.push_back( '\f' ); break;
					case 'n': out.push_back( '\n' ); break;
					case 'r': out.push_back( '\r' ); break;
					case 't': out.push_back( '\t' ); break;
					case 'u':
					{
						if ( m_pos + 4 > m_len ) return false;
						char hex[5] = { m_data[m_pos], m_data[m_pos + 1], m_data[m_pos + 2], m_data[m_pos + 3], 0 };
						m_pos += 4;
						uint32_t cp = (uint32_t)strtoul( hex, nullptr, 16 );
						AppendUtf8( out, cp );
						break;
					}
					default: out.push_back( e ); break;
				}
			}
			else
			{
				out.push_back( c );
			}
		}
		return false;
	}

	bool ParseNumber( JsonValue &out )
	{
		size_t start = m_pos;
		if ( m_data[m_pos] == '-' ) ++m_pos;
		while ( m_pos < m_len && isdigit( (unsigned char)m_data[m_pos] ) ) ++m_pos;
		if ( m_pos < m_len && m_data[m_pos] == '.' )
		{
			++m_pos;
			while ( m_pos < m_len && isdigit( (unsigned char)m_data[m_pos] ) ) ++m_pos;
		}
		if ( m_pos < m_len && ( m_data[m_pos] == 'e' || m_data[m_pos] == 'E' ) )
		{
			++m_pos;
			if ( m_pos < m_len && ( m_data[m_pos] == '+' || m_data[m_pos] == '-' ) ) ++m_pos;
			while ( m_pos < m_len && isdigit( (unsigned char)m_data[m_pos] ) ) ++m_pos;
		}
		std::string numStr( m_data + start, m_pos - start );
		out.type = JsonValue::kNumber;
		out.numVal = strtod( numStr.c_str(), nullptr );
		out.strVal = numStr;
		return true;
	}

	bool ParseArray( JsonValue &out )
	{
		out.type = JsonValue::kArray;
		++m_pos; // '['
		SkipWs();
		if ( m_pos < m_len && m_data[m_pos] == ']' ) { ++m_pos; return true; }
		while ( m_pos < m_len )
		{
			JsonValue elem;
			if ( !ParseValue( elem ) ) return false;
			out.arrVal.push_back( std::move( elem ) );
			SkipWs();
			if ( m_pos < m_len && m_data[m_pos] == ',' ) { ++m_pos; continue; }
			if ( m_pos < m_len && m_data[m_pos] == ']' ) { ++m_pos; return true; }
			return false;
		}
		return false;
	}

	bool ParseObject( JsonValue &out )
	{
		out.type = JsonValue::kObject;
		++m_pos; // '{'
		SkipWs();
		if ( m_pos < m_len && m_data[m_pos] == '}' ) { ++m_pos; return true; }
		while ( m_pos < m_len )
		{
			SkipWs();
			std::string key;
			if ( !ParseString( key ) ) return false;
			SkipWs();
			if ( m_pos >= m_len || m_data[m_pos] != ':' ) return false;
			++m_pos;
			JsonValue val;
			if ( !ParseValue( val ) ) return false;
			out.objVal[key] = std::move( val );
			SkipWs();
			if ( m_pos < m_len && m_data[m_pos] == ',' ) { ++m_pos; continue; }
			if ( m_pos < m_len && m_data[m_pos] == '}' ) { ++m_pos; return true; }
			return false;
		}
		return false;
	}
};

static bool ParseJsonBody( const std::vector<uint8_t> &body, JsonValue &out, std::string &outError )
{
	if ( body.empty() )
	{
		outError = "Empty JSON response";
		return false;
	}
	JsonParser parser( reinterpret_cast<const char *>( body.data() ), body.size() );
	if ( !parser.Parse( out ) )
	{
		outError = "Failed to parse JSON response";
		return false;
	}
	return true;
}

static uint64_t ExtractSteamIdFromJwt( const std::string &jwt )
{
	size_t p1 = jwt.find( '.' );
	if ( p1 == std::string::npos ) return 0;
	size_t p2 = jwt.find( '.', p1 + 1 );
	if ( p2 == std::string::npos ) return 0;
	std::vector<uint8_t> payload;
	Base64Decode( jwt.substr( p1 + 1, p2 - p1 - 1 ), payload );
	JsonValue root;
	std::string err;
	if ( ParseJsonBody( payload, root, err ) )
	{
		if ( const JsonValue *sub = root.Get( "sub" ) )
			return sub->AsU64();
	}
	return 0;
}

// ============================================================================
// Minimal Protobuf Wire Encoder & Decoder (for Steam CM + ContentManifest)
// ============================================================================

class ProtoWriter
{
public:
	void WriteVarintRaw( uint64_t v )
	{
		while ( v >= 0x80 )
		{
			m_buf.push_back( (uint8_t)( ( v & 0x7F ) | 0x80 ) );
			v >>= 7;
		}
		m_buf.push_back( (uint8_t)v );
	}

	void WriteTag( uint32_t field, uint32_t wireType )
	{
		WriteVarintRaw( ( (uint64_t)field << 3 ) | wireType );
	}

	void WriteVarint( uint32_t field, uint64_t v )
	{
		WriteTag( field, 0 );
		WriteVarintRaw( v );
	}

	void WriteFixed64( uint32_t field, uint64_t v )
	{
		WriteTag( field, 1 );
		for ( int i = 0; i < 8; ++i ) m_buf.push_back( (uint8_t)( ( v >> ( i * 8 ) ) & 0xFF ) );
	}

	void WriteFixed32( uint32_t field, uint32_t v )
	{
		WriteTag( field, 5 );
		WriteLE32( m_buf, v );
	}

	void WriteBytes( uint32_t field, const uint8_t *data, size_t len )
	{
		WriteTag( field, 2 );
		WriteVarintRaw( len );
		m_buf.insert( m_buf.end(), data, data + len );
	}

	void WriteString( uint32_t field, const std::string &s )
	{
		WriteBytes( field, reinterpret_cast<const uint8_t *>( s.data() ), s.size() );
	}

	const std::vector<uint8_t> &Data() const { return m_buf; }

private:
	std::vector<uint8_t> m_buf;
};

struct ProtoField
{
	uint32_t field = 0;
	uint32_t wireType = 0;
	uint64_t varintVal = 0;
	const uint8_t *bytesPtr = nullptr;
	size_t bytesLen = 0;
};

class ProtoReader
{
public:
	ProtoReader( const uint8_t *data, size_t len ) : m_data( data ), m_len( len ), m_pos( 0 ) {}

	bool Next( ProtoField &out )
	{
		if ( m_pos >= m_len ) return false;
		uint64_t tag = 0;
		if ( !ReadVarint( tag ) ) return false;
		out = ProtoField();
		out.field = (uint32_t)( tag >> 3 );
		out.wireType = (uint32_t)( tag & 7 );
		switch ( out.wireType )
		{
			case 0: // Varint
				return ReadVarint( out.varintVal );
			case 1: // 64-bit
				if ( m_pos + 8 > m_len ) return false;
				out.varintVal = 0;
				for ( int i = 0; i < 8; ++i ) out.varintVal |= ( (uint64_t)m_data[m_pos + i] << ( i * 8 ) );
				m_pos += 8;
				return true;
			case 2: // Length-delimited
			{
				uint64_t len = 0;
				if ( !ReadVarint( len ) || m_pos + len > m_len ) return false;
				out.bytesPtr = m_data + m_pos;
				out.bytesLen = (size_t)len;
				m_pos += (size_t)len;
				return true;
			}
			case 5: // 32-bit
				if ( m_pos + 4 > m_len ) return false;
				out.varintVal = ReadLE32( m_data + m_pos );
				m_pos += 4;
				return true;
			default:
				return false;
		}
	}

private:
	const uint8_t *m_data;
	size_t m_len;
	size_t m_pos;

	bool ReadVarint( uint64_t &out )
	{
		out = 0;
		int shift = 0;
		while ( m_pos < m_len && shift < 64 )
		{
			uint8_t b = m_data[m_pos++];
			out |= (uint64_t)( b & 0x7F ) << shift;
			if ( ( b & 0x80 ) == 0 ) return true;
			shift += 7;
		}
		return false;
	}
};

// ============================================================================
// Steam Web API HTTP helpers
// ============================================================================

static bool SteamApiPostForm(
	const std::string &url,
	const std::vector<std::pair<std::string, std::string>> &formFields,
	const WorkshopJni::HttpProxyConfig &proxy,
	JsonValue &outJson,
	std::string &outError )
{
	std::string body;
	for ( size_t i = 0; i < formFields.size(); ++i )
	{
		if ( i > 0 ) body.push_back( '&' );
		body += UrlEncode( formFields[i].first );
		body.push_back( '=' );
		body += UrlEncode( formFields[i].second );
	}

	std::vector<std::pair<std::string, std::string>> headers;
	headers.push_back( { "Content-Type", "application/x-www-form-urlencoded" } );

	WorkshopJni::HttpResponse resp;
	if ( !WorkshopJni::HttpRequest( "POST", url, headers,
		reinterpret_cast<const uint8_t *>( body.data() ), body.size(), proxy, resp ) )
	{
		outError = resp.error;
		return false;
	}
	if ( resp.statusCode < 200 || resp.statusCode >= 300 )
	{
		outError = "HTTP " + std::to_string( resp.statusCode );
		return false;
	}
	return ParseJsonBody( resp.body, outJson, outError );
}

static bool SteamApiGetJson(
	const std::string &url,
	const WorkshopJni::HttpProxyConfig &proxy,
	JsonValue &outJson,
	std::string &outError )
{
	WorkshopJni::HttpResponse resp;
	if ( !WorkshopJni::HttpRequest( "GET", url, {}, nullptr, 0, proxy, resp ) )
	{
		outError = resp.error;
		return false;
	}
	if ( resp.statusCode < 200 || resp.statusCode >= 300 )
	{
		outError = "HTTP " + std::to_string( resp.statusCode );
		return false;
	}
	return ParseJsonBody( resp.body, outJson, outError );
}

static WorkshopItem ParsePublishedFileJson( const JsonValue &obj )
{
	WorkshopItem item;
	if ( const JsonValue *v = obj.Get( "publishedfileid" ) ) item.publishedFileId = v->AsU64();
	if ( const JsonValue *v = obj.Get( "consumer_appid" ) ) item.appId = (uint32_t)v->AsU64( kHL2AppId );
	if ( item.appId == 0 )
	{
		if ( const JsonValue *v = obj.Get( "consumer_app_id" ) ) item.appId = (uint32_t)v->AsU64( kHL2AppId );
	}
	if ( item.appId == 0 ) item.appId = kHL2AppId;
	if ( const JsonValue *v = obj.Get( "hcontent_file" ) ) item.hcontentFile = v->AsU64();
	if ( const JsonValue *v = obj.Get( "file_size" ) ) item.fileSize = v->AsU64();
	if ( const JsonValue *v = obj.Get( "time_updated" ) ) item.timeUpdated = v->AsU64();
	if ( const JsonValue *v = obj.Get( "subscriptions" ) ) item.subscriptions = (uint32_t)v->AsU64();
	if ( const JsonValue *v = obj.Get( "title" ) ) item.title = v->AsString();
	if ( const JsonValue *v = obj.Get( "short_description" ) ) item.description = v->AsString();
	if ( item.description.empty() )
	{
		if ( const JsonValue *v = obj.Get( "file_description" ) ) item.description = v->AsString();
		else if ( const JsonValue *v = obj.Get( "description" ) ) item.description = v->AsString();
	}
	if ( const JsonValue *v = obj.Get( "creator" ) ) item.creator = v->AsString();
	if ( const JsonValue *v = obj.Get( "preview_url" ) ) item.previewUrl = v->AsString();
	if ( const JsonValue *v = obj.Get( "file_url" ) ) item.fileUrl = v->AsString();
	if ( const JsonValue *v = obj.Get( "filename" ) ) item.filename = v->AsString();
	return item;
}

static void ExtractPublishedFileIdsFromHtml( const std::string &html, std::vector<uint64_t> &outIds )
{
	std::set<uint64_t> seen;
	const std::string markers[] = {
		"data-publishedfileid=\"",
		"sharedfiles/filedetails/?id=",
	};

	for ( const std::string &marker : markers )
	{
		size_t pos = 0;
		while ( ( pos = html.find( marker, pos ) ) != std::string::npos )
		{
			pos += marker.size();
			size_t end = pos;
			while ( end < html.size() && isdigit( (unsigned char)html[end] ) ) ++end;
			if ( end > pos )
			{
				uint64_t id = ParseU64( html.substr( pos, end - pos ) );
				if ( id > 0 && seen.insert( id ).second )
				{
					outIds.push_back( id );
				}
			}
			pos = end;
		}
		if ( !outIds.empty() )
			break;
	}
}

// ============================================================================
// Steam CM Binary Message Helpers (WebSocket)
// ============================================================================

static const uint32_t kProtoMask = 0x80000000u;
static const uint32_t kEMsgMulti = 1;
static const uint32_t kEMsgServiceMethodResponse = 147;
static const uint32_t kEMsgServiceMethodCallFromClient = 151;
static const uint32_t kEMsgClientLogonResponse = 751;
static const uint32_t kEMsgClientGetDepotDecryptionKey = 5438;
static const uint32_t kEMsgClientGetDepotDecryptionKeyResponse = 5439;
static const uint32_t kEMsgClientLogon = 5514;

struct CmHeader
{
	uint64_t steamId = 0;
	int32_t sessionId = 0;
	uint64_t jobSource = 0;
	uint64_t jobTarget = 0;
	std::string targetJobName;
	int32_t eresult = 0;
};

static std::vector<uint8_t> BuildCmPacket( uint32_t emsg, const CmHeader &hdr, const std::vector<uint8_t> &body )
{
	ProtoWriter pw;
	if ( hdr.steamId != 0 ) pw.WriteFixed64( 1, hdr.steamId );
	if ( hdr.sessionId != 0 ) pw.WriteVarint( 2, (uint64_t)(uint32_t)hdr.sessionId );
	if ( hdr.jobSource != 0 ) pw.WriteFixed64( 10, hdr.jobSource );
	if ( hdr.jobTarget != 0 ) pw.WriteFixed64( 11, hdr.jobTarget );
	if ( !hdr.targetJobName.empty() ) pw.WriteString( 12, hdr.targetJobName );

	const std::vector<uint8_t> &hdrBytes = pw.Data();
	std::vector<uint8_t> pkt;
	pkt.reserve( 8 + hdrBytes.size() + body.size() );
	WriteLE32( pkt, emsg | kProtoMask );
	WriteLE32( pkt, (uint32_t)hdrBytes.size() );
	pkt.insert( pkt.end(), hdrBytes.begin(), hdrBytes.end() );
	pkt.insert( pkt.end(), body.begin(), body.end() );
	return pkt;
}

struct CmMessage
{
	uint32_t emsg = 0;
	CmHeader header;
	std::vector<uint8_t> body;
};

static bool ParseCmPacket( const uint8_t *data, size_t len, std::vector<CmMessage> &outMsgs )
{
	if ( len < 8 ) return false;
	uint32_t rawEmsg = ReadLE32( data );
	uint32_t emsg = rawEmsg & ~kProtoMask;
	bool isProto = ( rawEmsg & kProtoMask ) != 0;
	if ( !isProto ) return true; // ignore non-proto control frames

	uint32_t hdrLen = ReadLE32( data + 4 );
	if ( 8 + (size_t)hdrLen > len ) return false;

	CmMessage msg;
	msg.emsg = emsg;

	ProtoReader hr( data + 8, hdrLen );
	ProtoField f;
	while ( hr.Next( f ) )
	{
		if ( f.field == 1 ) msg.header.steamId = f.varintVal;
		else if ( f.field == 2 ) msg.header.sessionId = (int32_t)f.varintVal;
		else if ( f.field == 10 ) msg.header.jobSource = f.varintVal;
		else if ( f.field == 11 ) msg.header.jobTarget = f.varintVal;
		else if ( f.field == 12 && f.bytesPtr ) msg.header.targetJobName.assign( (const char *)f.bytesPtr, f.bytesLen );
		else if ( f.field == 13 ) msg.header.eresult = (int32_t)f.varintVal;
	}

	const uint8_t *bodyPtr = data + 8 + hdrLen;
	size_t bodyLen = len - 8 - hdrLen;

	if ( emsg == kEMsgMulti )
	{
		uint32_t sizeUnzipped = 0;
		const uint8_t *multiBody = nullptr;
		size_t multiLen = 0;
		ProtoReader mr( bodyPtr, bodyLen );
		while ( mr.Next( f ) )
		{
			if ( f.field == 1 ) sizeUnzipped = (uint32_t)f.varintVal;
			else if ( f.field == 2 ) { multiBody = f.bytesPtr; multiLen = f.bytesLen; }
		}
		if ( !multiBody || multiLen == 0 ) return true;

		std::vector<uint8_t> inflated;
		const uint8_t *streamPtr = multiBody;
		size_t streamLen = multiLen;
		if ( sizeUnzipped > 0 )
		{
			std::string zerr;
			if ( !WorkshopJni::DecompressGzip( multiBody, multiLen, inflated, zerr ) )
				return false;
			streamPtr = inflated.data();
			streamLen = inflated.size();
		}

		size_t pos = 0;
		while ( pos + 4 <= streamLen )
		{
			uint32_t subLen = ReadLE32( streamPtr + pos );
			pos += 4;
			if ( pos + subLen > streamLen ) break;
			ParseCmPacket( streamPtr + pos, subLen, outMsgs );
			pos += subLen;
		}
		return true;
	}

	msg.body.assign( bodyPtr, bodyPtr + bodyLen );
	outMsgs.push_back( std::move( msg ) );
	return true;
}

// ============================================================================
// SteamPipe ContentManifest Parser
// ============================================================================

struct ManifestChunk
{
	uint8_t sha[20];
	uint32_t crc = 0;
	uint64_t offset = 0;
	uint32_t cbOriginal = 0;
	uint32_t cbCompressed = 0;
};

struct ManifestFile
{
	std::string filename;
	uint64_t size = 0;
	uint32_t flags = 0;
	std::vector<ManifestChunk> chunks;
};

static bool ParseSteamManifest(
	const uint8_t *rawBytes,
	size_t rawLen,
	const uint8_t depotKey[32],
	std::vector<ManifestFile> &outFiles,
	std::string &outError )
{
	outFiles.clear();

	std::vector<uint8_t> manifestBuf;
	const uint8_t *data = rawBytes;
	size_t len = rawLen;

	if ( rawLen >= 4 && rawBytes[0] == 'P' && rawBytes[1] == 'K' && rawBytes[2] == 0x03 && rawBytes[3] == 0x04 )
	{
		if ( !WorkshopJni::ExtractZipFirstEntry( rawBytes, rawLen, manifestBuf, outError ) )
			return false;
		data = manifestBuf.data();
		len = manifestBuf.size();
	}

	const uint8_t *payloadPtr = nullptr;
	size_t payloadLen = 0;
	bool filenamesEncrypted = false;

	size_t pos = 0;
	while ( pos + 8 <= len )
	{
		uint32_t magic = ReadLE32( data + pos );
		pos += 4;
		if ( magic == 0x32C415ABu ) // END_MAGIC
			break;
		uint32_t secLen = ReadLE32( data + pos );
		pos += 4;
		if ( pos + secLen > len )
		{
			outError = "Truncated Steam manifest section";
			return false;
		}
		if ( magic == 0x71F617D0u ) // PAYLOAD_MAGIC
		{
			payloadPtr = data + pos;
			payloadLen = secLen;
		}
		else if ( magic == 0x1F4812BEu ) // METADATA_MAGIC
		{
			ProtoReader mr( data + pos, secLen );
			ProtoField f;
			while ( mr.Next( f ) )
			{
				if ( f.field == 4 ) filenamesEncrypted = ( f.varintVal != 0 );
			}
		}
		pos += secLen;
	}

	if ( !payloadPtr || payloadLen == 0 )
	{
		outError = "Steam manifest missing payload section";
		return false;
	}

	ProtoReader pr( payloadPtr, payloadLen );
	ProtoField pf;
	while ( pr.Next( pf ) )
	{
		if ( pf.field != 1 || !pf.bytesPtr ) continue;
		ManifestFile mf;
		ProtoReader fr( pf.bytesPtr, pf.bytesLen );
		ProtoField ff;
		while ( fr.Next( ff ) )
		{
			if ( ff.field == 1 && ff.bytesPtr )
			{
				mf.filename.assign( reinterpret_cast<const char *>( ff.bytesPtr ), ff.bytesLen );
			}
			else if ( ff.field == 2 ) mf.size = ff.varintVal;
			else if ( ff.field == 3 ) mf.flags = (uint32_t)ff.varintVal;
			else if ( ff.field == 6 && ff.bytesPtr )
			{
				ManifestChunk mc;
				memset( mc.sha, 0, sizeof( mc.sha ) );
				ProtoReader cr( ff.bytesPtr, ff.bytesLen );
				ProtoField cf;
				while ( cr.Next( cf ) )
				{
					if ( cf.field == 1 && cf.bytesPtr && cf.bytesLen == 20 )
						memcpy( mc.sha, cf.bytesPtr, 20 );
					else if ( cf.field == 2 ) mc.crc = (uint32_t)cf.varintVal;
					else if ( cf.field == 3 ) mc.offset = cf.varintVal;
					else if ( cf.field == 4 ) mc.cbOriginal = (uint32_t)cf.varintVal;
					else if ( cf.field == 5 ) mc.cbCompressed = (uint32_t)cf.varintVal;
				}
				mf.chunks.push_back( mc );
			}
		}

		if ( filenamesEncrypted && !mf.filename.empty() )
		{
			std::vector<uint8_t> encBytes, decBytes;
			Base64Decode( mf.filename, encBytes );
			std::string decErr;
			if ( WorkshopJni::SteamSymmetricDecrypt( depotKey, encBytes.data(), encBytes.size(), decBytes, decErr ) )
			{
				while ( !decBytes.empty() && decBytes.back() == 0 ) decBytes.pop_back();
				mf.filename.assign( reinterpret_cast<const char *>( decBytes.data() ), decBytes.size() );
			}
		}

		outFiles.push_back( std::move( mf ) );
	}

	return !outFiles.empty();
}

} // anonymous namespace

// ============================================================================
// Authentication Implementation
// ============================================================================

bool BeginQrLogin(
	const WorkshopJni::HttpProxyConfig &proxy,
	AuthSession &outSession,
	std::string &outError )
{
	outSession = AuthSession();

	// Build CAuthentication_BeginAuthSessionViaQR_Request as protobuf so Steam honors
	// nested device_details.platform_type = 1 (SteamClient) and mints a persistent
	// client refresh_token usable for Steam CM logon and SteamPipe downloads.
	ProtoWriter devPw;
	devPw.WriteString( 1, "HL2 Android SourceEngine" ); // device_friendly_name
	devPw.WriteVarint( 2, 1 );                          // platform_type = SteamClient
	devPw.WriteVarint( 3, 16 );                         // os_type = Linux

	ProtoWriter reqPw;
	reqPw.WriteString( 1, "HL2 Android SourceEngine" ); // device_friendly_name
	reqPw.WriteVarint( 2, 1 );                          // platform_type = SteamClient
	reqPw.WriteBytes( 3, devPw.Data().data(), devPw.Data().size() ); // device_details
	reqPw.WriteString( 4, "Client" );                   // website_id

	JsonValue root;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "input_protobuf_encoded", Base64Encode( reqPw.Data().data(), reqPw.Data().size() ) },
	};
	if ( !SteamApiPostForm(
		"https://api.steampowered.com/IAuthenticationService/BeginAuthSessionViaQR/v1/?format=json",
		fields, proxy, root, outError ) )
	{
		return false;
	}

	const JsonValue *resp = root.Get( "response" );
	if ( !resp )
	{
		outError = "Missing response in BeginAuthSessionViaQR";
		return false;
	}

	const JsonValue *cid = resp->Get( "client_id" );
	const JsonValue *rid = resp->Get( "request_id" );
	const JsonValue *url = resp->Get( "challenge_url" );
	if ( !cid || !rid || !url || url->AsString().empty() )
	{
		outError = "Invalid QR session response from Steam";
		return false;
	}

	outSession.active = true;
	outSession.isQr = true;
	outSession.hadRemoteInteraction = false;
	outSession.clientId = cid->AsU64();
	outSession.requestIdBase64 = rid->AsString();
	outSession.challengeUrl = url->AsString();
	if ( const JsonValue *iv = resp->Get( "interval" ) )
	{
		int sec = (int)iv->AsI64( 5 );
		outSession.pollIntervalSec = ( sec >= 2 && sec <= 30 ) ? sec : 5;
	}
	return true;
}

bool BeginPasswordLogin(
	const std::string &username,
	const std::string &password,
	const WorkshopJni::HttpProxyConfig &proxy,
	AuthSession &outSession,
	std::string &outError )
{
	outSession = AuthSession();
	if ( username.empty() || password.empty() )
	{
		outError = "Username and password are required";
		return false;
	}

	// Step 1: Fetch RSA public key
	JsonValue rsaRoot;
	std::string rsaUrl = "https://api.steampowered.com/IAuthenticationService/GetPasswordRSAPublicKey/v1/?account_name="
		+ UrlEncode( username );
	if ( !SteamApiGetJson( rsaUrl, proxy, rsaRoot, outError ) )
		return false;

	const JsonValue *rsaResp = rsaRoot.Get( "response" );
	if ( !rsaResp )
	{
		outError = "Missing response in GetPasswordRSAPublicKey";
		return false;
	}
	std::string modHex = rsaResp->Get( "publickey_mod" ) ? rsaResp->Get( "publickey_mod" )->AsString() : "";
	std::string expHex = rsaResp->Get( "publickey_exp" ) ? rsaResp->Get( "publickey_exp" )->AsString() : "";
	std::string timestamp = rsaResp->Get( "timestamp" ) ? rsaResp->Get( "timestamp" )->AsString() : "";
	if ( modHex.empty() || expHex.empty() || timestamp.empty() )
	{
		outError = "Steam returned invalid RSA public key";
		return false;
	}

	// Step 2: RSA-PKCS1 encrypt password
	std::vector<uint8_t> cipher;
	if ( !WorkshopJni::RsaEncryptPkcs1( modHex, expHex, password, cipher, outError ) )
		return false;
	std::string encPasswordB64 = Base64Encode( cipher.data(), cipher.size() );

	// Step 3: BeginAuthSessionViaCredentials via protobuf so nested device_details
	// sets platform_type = 1 (SteamClient) and persistence = 1 (Persistent).
	ProtoWriter devPw;
	devPw.WriteString( 1, "HL2 Android SourceEngine" ); // device_friendly_name
	devPw.WriteVarint( 2, 1 );                          // platform_type = SteamClient
	devPw.WriteVarint( 3, 16 );                         // os_type = Linux

	ProtoWriter reqPw;
	reqPw.WriteString( 1, "HL2 Android SourceEngine" ); // device_friendly_name
	reqPw.WriteString( 2, username );                   // account_name
	reqPw.WriteString( 3, encPasswordB64 );             // encrypted_password
	reqPw.WriteVarint( 4, ParseU64( timestamp ) );      // encryption_timestamp
	reqPw.WriteVarint( 5, 1 );                          // remember_login = true
	reqPw.WriteVarint( 6, 1 );                          // platform_type = SteamClient
	reqPw.WriteVarint( 7, 1 );                          // persistence = Persistent
	reqPw.WriteString( 8, "Client" );                   // website_id
	reqPw.WriteBytes( 9, devPw.Data().data(), devPw.Data().size() ); // device_details

	JsonValue authRoot;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "input_protobuf_encoded", Base64Encode( reqPw.Data().data(), reqPw.Data().size() ) },
	};
	if ( !SteamApiPostForm(
		"https://api.steampowered.com/IAuthenticationService/BeginAuthSessionViaCredentials/v1/?format=json",
		fields, proxy, authRoot, outError ) )
	{
		return false;
	}

	const JsonValue *resp = authRoot.Get( "response" );
	if ( !resp )
	{
		outError = "Invalid credential login response";
		return false;
	}
	const JsonValue *cid = resp->Get( "client_id" );
	const JsonValue *rid = resp->Get( "request_id" );
	if ( !cid || !rid || cid->AsU64() == 0 )
	{
		outError = "Login rejected by Steam (check username/password)";
		return false;
	}

	outSession.active = true;
	outSession.isQr = false;
	outSession.hadRemoteInteraction = false;
	outSession.clientId = cid->AsU64();
	outSession.requestIdBase64 = rid->AsString();
	outSession.accountName = username;
	if ( const JsonValue *sid = resp->Get( "steamid" ) ) outSession.steamId = sid->AsU64();
	if ( const JsonValue *iv = resp->Get( "interval" ) )
	{
		int sec = (int)iv->AsI64( 5 );
		outSession.pollIntervalSec = ( sec >= 2 && sec <= 30 ) ? sec : 5;
	}

	// Inspect allowed_confirmations (prefer DeviceConfirm when mobile app approval is available,
	// while still allowing the user to type a 5-char DeviceCode if they prefer).
	outSession.requiredGuard = kGuardNone;
	bool hasDeviceConfirm = false;
	bool hasDeviceCode = false;
	bool hasEmailCode = false;
	if ( const JsonValue *confs = resp->Get( "allowed_confirmations" ) )
	{
		if ( confs->type == JsonValue::kArray )
		{
			for ( const auto &c : confs->arrVal )
			{
				int ctype = c.Get( "confirmation_type" ) ? (int)c.Get( "confirmation_type" )->AsI64() : 0;
				if ( ctype == 4 ) hasDeviceConfirm = true;
				else if ( ctype == 3 ) hasDeviceCode = true;
				else if ( ctype == 2 ) hasEmailCode = true;
			}
		}
	}
	if ( hasDeviceConfirm ) outSession.requiredGuard = kGuardDeviceConfirm;
	else if ( hasDeviceCode ) outSession.requiredGuard = kGuardDeviceCode;
	else if ( hasEmailCode ) outSession.requiredGuard = kGuardEmailCode;

	return true;
}

bool SubmitSteamGuardCode(
	const AuthSession &session,
	const std::string &code,
	EGuardType codeType,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError )
{
	if ( !session.active || session.clientId == 0 || session.steamId == 0 )
	{
		outError = "No active password login session";
		return false;
	}
	int ct = ( codeType == kGuardEmailCode ) ? 2 : 3;
	JsonValue root;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "client_id", std::to_string( session.clientId ) },
		{ "steamid", std::to_string( session.steamId ) },
		{ "code", code },
		{ "code_type", std::to_string( ct ) },
	};
	return SteamApiPostForm(
		"https://api.steampowered.com/IAuthenticationService/UpdateAuthSessionWithSteamGuardCode/v1/",
		fields, proxy, root, outError );
}

bool PollAuthSession(
	AuthSession &ioSession,
	const WorkshopJni::HttpProxyConfig &proxy,
	SteamAuthState &outAuth,
	bool &outStillPending,
	std::string &outError )
{
	outStillPending = true;
	if ( !ioSession.active )
	{
		outStillPending = false;
		outError = "Auth session is not active";
		return false;
	}

	JsonValue root;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "client_id", std::to_string( ioSession.clientId ) },
		{ "request_id", ioSession.requestIdBase64 },
	};
	if ( !SteamApiPostForm(
		"https://api.steampowered.com/IAuthenticationService/PollAuthSessionStatus/v1/",
		fields, proxy, root, outError ) )
	{
		return false;
	}

	const JsonValue *resp = root.Get( "response" );
	if ( !resp )
	{
		outError = "Empty PollAuthSessionStatus response";
		return false;
	}

	if ( const JsonValue *newUrl = resp->Get( "new_challenge_url" ) )
	{
		if ( !newUrl->AsString().empty() ) ioSession.challengeUrl = newUrl->AsString();
	}
	if ( const JsonValue *newCid = resp->Get( "new_client_id" ) )
	{
		if ( newCid->AsU64() != 0 ) ioSession.clientId = newCid->AsU64();
	}
	if ( const JsonValue *hri = resp->Get( "had_remote_interaction" ) )
	{
		if ( hri->type == JsonValue::kBool && hri->boolVal )
			ioSession.hadRemoteInteraction = true;
	}

	std::string refreshToken = resp->Get( "refresh_token" ) ? resp->Get( "refresh_token" )->AsString() : "";
	std::string accessToken = resp->Get( "access_token" ) ? resp->Get( "access_token" )->AsString() : "";
	if ( !refreshToken.empty() || !accessToken.empty() )
	{
		outAuth.loggedIn = true;
		outAuth.refreshToken = refreshToken;
		outAuth.accessToken = accessToken;
		outAuth.accountName = resp->Get( "account_name" ) ? resp->Get( "account_name" )->AsString() : ioSession.accountName;
		outAuth.steamId = ioSession.steamId;
		if ( outAuth.steamId == 0 && !refreshToken.empty() )
		{
			outAuth.steamId = ExtractSteamIdFromJwt( refreshToken );
		}
		if ( outAuth.steamId == 0 && !accessToken.empty() )
		{
			outAuth.steamId = ExtractSteamIdFromJwt( accessToken );
		}
		if ( outAuth.accessToken.empty() && !outAuth.refreshToken.empty() && outAuth.steamId != 0 )
		{
			std::string refErr;
			RefreshAccessToken( outAuth, proxy, refErr );
		}
		ioSession.active = false;
		outStillPending = false;
		return true;
	}

	outStillPending = true;
	return true;
}

bool RefreshAccessToken(
	SteamAuthState &ioAuth,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError )
{
	if ( ioAuth.refreshToken.empty() || ioAuth.steamId == 0 )
	{
		outError = "No saved refresh token";
		return false;
	}
	JsonValue root;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "refresh_token", ioAuth.refreshToken },
		{ "steamid", std::to_string( ioAuth.steamId ) },
	};
	if ( !SteamApiPostForm(
		"https://api.steampowered.com/IAuthenticationService/GenerateAccessTokenForApp/v1/",
		fields, proxy, root, outError ) )
	{
		return false;
	}
	const JsonValue *resp = root.Get( "response" );
	if ( resp && resp->Get( "access_token" ) && !resp->Get( "access_token" )->AsString().empty() )
	{
		ioAuth.accessToken = resp->Get( "access_token" )->AsString();
		ioAuth.loggedIn = true;
		return true;
	}
	outError = "Failed to refresh access_token";
	return false;
}

// ============================================================================
// Workshop Catalog & Subscription Implementation
// ============================================================================

bool GetPublishedFileDetails(
	const std::vector<uint64_t> &ids,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<WorkshopItem> &outItems,
	std::string &outError )
{
	outItems.clear();
	if ( ids.empty() ) return true;

	std::vector<std::pair<std::string, std::string>> fields;
	fields.push_back( { "itemcount", std::to_string( ids.size() ) } );
	for ( size_t i = 0; i < ids.size(); ++i )
	{
		fields.push_back( { "publishedfileids[" + std::to_string( i ) + "]", std::to_string( ids[i] ) } );
	}

	JsonValue root;
	if ( !SteamApiPostForm(
		"https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/",
		fields, proxy, root, outError ) )
	{
		return false;
	}

	const JsonValue *resp = root.Get( "response" );
	const JsonValue *arr = resp ? resp->Get( "publishedfiledetails" ) : nullptr;
	if ( !arr || arr->type != JsonValue::kArray )
	{
		outError = "Invalid GetPublishedFileDetails response";
		return false;
	}

	for ( const auto &entry : arr->arrVal )
	{
		int result = entry.Get( "result" ) ? (int)entry.Get( "result" )->AsI64( 1 ) : 1;
		if ( result != 1 ) continue;
		WorkshopItem item = ParsePublishedFileJson( entry );
		if ( item.publishedFileId != 0 )
		{
			outItems.push_back( std::move( item ) );
		}
	}
	return true;
}

bool QueryWorkshop(
	const SteamAuthState &auth,
	EWorkshopSort sortMode,
	const std::string &searchText,
	int page,
	int perPage,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<WorkshopItem> &outItems,
	int &outTotal,
	std::string &outError )
{
	outItems.clear();
	outTotal = 0;
	if ( page < 1 ) page = 1;
	if ( perPage < 1 || perPage > 30 ) perPage = 15;

	// Mode 1: Subscribed items for logged-in user
	if ( sortMode == kSortSubscribed )
	{
		if ( !auth.loggedIn || auth.steamId == 0 )
		{
			outError = "Please log in to Steam first to view subscriptions";
			return false;
		}

		// Try Steam Community subscriptions page (returns IDs), then enrich via GetPublishedFileDetails.
		std::string url = "https://steamcommunity.com/profiles/" + std::to_string( auth.steamId )
			+ "/myworkshopfiles/?appid=" + std::to_string( kHL2AppId )
			+ "&browsefilter=mysubscriptions&numperpage=" + std::to_string( perPage )
			+ "&p=" + std::to_string( page );
		std::vector<std::pair<std::string, std::string>> headers;
		if ( !auth.accessToken.empty() )
		{
			headers.push_back( { "Cookie", "steamLoginSecure=" + std::to_string( auth.steamId ) + "%7C%7C" + auth.accessToken } );
		}
		WorkshopJni::HttpResponse resp;
		if ( WorkshopJni::HttpRequest( "GET", url, headers, nullptr, 0, proxy, resp ) && resp.statusCode == 200 )
		{
			std::string html( reinterpret_cast<const char *>( resp.body.data() ), resp.body.size() );
			std::vector<uint64_t> ids;
			ExtractPublishedFileIdsFromHtml( html, ids );
			if ( !ids.empty() )
			{
				if ( GetPublishedFileDetails( ids, proxy, outItems, outError ) )
				{
					outTotal = (int)outItems.size();
					return true;
				}
			}
		}

		// Fallback: IPublishedFileService/GetUserFiles/v1 with access_token (type=4 = subscribed/favorites)
		if ( !auth.accessToken.empty() )
		{
			std::string apiUrl = "https://api.steampowered.com/IPublishedFileService/GetUserFiles/v1/?access_token="
				+ UrlEncode( auth.accessToken )
				+ "&steamid=" + std::to_string( auth.steamId )
				+ "&appid=" + std::to_string( kHL2AppId )
				+ "&page=" + std::to_string( page )
				+ "&numperpage=" + std::to_string( perPage )
				+ "&type=myfiles&return_short_description=1&return_metadata=1";
			JsonValue root;
			if ( SteamApiGetJson( apiUrl, proxy, root, outError ) )
			{
				const JsonValue *r = root.Get( "response" );
				if ( r )
				{
					outTotal = r->Get( "total" ) ? (int)r->Get( "total" )->AsI64() : 0;
					if ( const JsonValue *arr = r->Get( "publishedfiledetails" ) )
					{
						for ( const auto &entry : arr->arrVal )
						{
							WorkshopItem it = ParsePublishedFileJson( entry );
							if ( it.publishedFileId != 0 ) outItems.push_back( std::move( it ) );
						}
					}
					return true;
				}
			}
		}

		if ( outItems.empty() && outError.empty() )
		{
			outError = "No subscribed HL2 Workshop items found (profile may be private)";
		}
		return outItems.empty() ? false : true;
	}

	// Mode 2: Authenticated IPublishedFileService/QueryFiles/v1 (fastest, structured JSON)
	if ( auth.loggedIn && !auth.accessToken.empty() )
	{
		int qtype = 0; // 0=RankedByVote, 1=RankedByPublicationDate, 3=RankedByTrend, 9=RankedByTotalUniqueSubscriptions
		if ( sortMode == kSortPopular ) qtype = 3;
		else if ( sortMode == kSortMostSubscribed ) qtype = 9;
		else if ( sortMode == kSortRecent ) qtype = 1;

		std::string url = "https://api.steampowered.com/IPublishedFileService/QueryFiles/v1/?access_token="
			+ UrlEncode( auth.accessToken )
			+ "&appid=" + std::to_string( kHL2AppId )
			+ "&query_type=" + std::to_string( qtype )
			+ "&page=" + std::to_string( page )
			+ "&numperpage=" + std::to_string( perPage )
			+ "&return_short_description=1&return_metadata=1&return_details=1";
		if ( !searchText.empty() )
		{
			url += "&search_text=" + UrlEncode( searchText );
		}

		JsonValue root;
		std::string apiErr;
		if ( SteamApiGetJson( url, proxy, root, apiErr ) )
		{
			const JsonValue *r = root.Get( "response" );
			if ( r && r->Get( "publishedfiledetails" ) )
			{
				outTotal = r->Get( "total" ) ? (int)r->Get( "total" )->AsI64() : 0;
				for ( const auto &entry : r->Get( "publishedfiledetails" )->arrVal )
				{
					WorkshopItem it = ParsePublishedFileJson( entry );
					if ( it.publishedFileId != 0 ) outItems.push_back( std::move( it ) );
				}
				return true;
			}
		}
	}

	// Mode 3: Public Steam Community Workshop browse fallback (works even without logging in!)
	std::string browseSort = "trend";
	if ( sortMode == kSortMostSubscribed ) browseSort = "totaluniquesubscribers";
	else if ( sortMode == kSortRecent ) browseSort = "mostrecent";

	std::string commUrl = "https://steamcommunity.com/workshop/browse/?appid=" + std::to_string( kHL2AppId )
		+ "&browsesort=" + browseSort
		+ "&section=readytouseitems&actualsort=" + browseSort
		+ "&numperpage=" + std::to_string( perPage )
		+ "&p=" + std::to_string( page );
	if ( !searchText.empty() )
	{
		commUrl += "&searchtext=" + UrlEncode( searchText );
	}

	WorkshopJni::HttpResponse resp;
	if ( !WorkshopJni::HttpRequest( "GET", commUrl, {}, nullptr, 0, proxy, resp ) )
	{
		outError = resp.error;
		return false;
	}
	if ( resp.statusCode < 200 || resp.statusCode >= 300 )
	{
		outError = "Workshop browse HTTP " + std::to_string( resp.statusCode );
		return false;
	}

	std::string html( reinterpret_cast<const char *>( resp.body.data() ), resp.body.size() );
	std::vector<uint64_t> ids;
	ExtractPublishedFileIdsFromHtml( html, ids );
	if ( ids.empty() )
	{
		outTotal = 0;
		return true;
	}
	if ( (int)ids.size() > perPage ) ids.resize( perPage );

	if ( !GetPublishedFileDetails( ids, proxy, outItems, outError ) )
		return false;

	outTotal = (int)outItems.size();
	return true;
}

bool SetItemSubscribed(
	const SteamAuthState &auth,
	uint64_t publishedFileId,
	bool subscribe,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::string &outError )
{
	if ( !auth.loggedIn || auth.accessToken.empty() )
	{
		outError = "Steam login required to subscribe/unsubscribe";
		return false;
	}

	std::string url = subscribe
		? "https://api.steampowered.com/IPublishedFileService/Subscribe/v1/"
		: "https://api.steampowered.com/IPublishedFileService/Unsubscribe/v1/";

	JsonValue root;
	std::vector<std::pair<std::string, std::string>> fields = {
		{ "access_token", auth.accessToken },
		{ "publishedfileid", std::to_string( publishedFileId ) },
		{ "list_type", "1" },
		{ "appid", std::to_string( kHL2AppId ) },
	};
	return SteamApiPostForm( url, fields, proxy, root, outError );
}

bool DownloadPreviewImage(
	const std::string &url,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<uint8_t> &outRgba,
	int &outWidth,
	int &outHeight,
	std::string &outError )
{
	if ( url.empty() )
	{
		outError = "No preview URL";
		return false;
	}
	WorkshopJni::HttpResponse resp;
	if ( !WorkshopJni::HttpRequest( "GET", url, {}, nullptr, 0, proxy, resp, nullptr, 15000 ) )
	{
		outError = resp.error;
		return false;
	}
	if ( resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.empty() )
	{
		outError = "Preview HTTP " + std::to_string( resp.statusCode );
		return false;
	}
	if ( !WorkshopJni::DecodeImageRGBA( resp.body.data(), resp.body.size(), outRgba, outWidth, outHeight ) )
	{
		outError = "Failed to decode preview image";
		return false;
	}
	return true;
}

// ============================================================================
// SteamPipe UGC + Legacy Downloader
// ============================================================================

struct CdnServer
{
	std::string host;
	bool useHttps = true;
};

static bool FetchSteamPipeCdnServers(
	uint32_t cellId,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<CdnServer> &outServers,
	std::string &outError )
{
	outServers.clear();
	JsonValue root;
	std::string url = "https://api.steampowered.com/IContentServerDirectoryService/GetServersForSteamPipe/v1/?cell_id="
		+ std::to_string( cellId ) + "&max_servers=20";
	if ( !SteamApiGetJson( url, proxy, root, outError ) )
		return false;

	const JsonValue *resp = root.Get( "response" );
	const JsonValue *arr = resp ? resp->Get( "servers" ) : nullptr;
	if ( !arr || arr->type != JsonValue::kArray )
	{
		outError = "No SteamPipe CDN servers returned";
		return false;
	}

	for ( const auto &s : arr->arrVal )
	{
		std::string type = s.Get( "type" ) ? s.Get( "type" )->AsString() : "";
		if ( type != "SteamCache" && type != "CDN" ) continue;
		std::string host = s.Get( "vhost" ) ? s.Get( "vhost" )->AsString() : "";
		if ( host.empty() && s.Get( "host" ) ) host = s.Get( "host" )->AsString();
		if ( host.empty() ) continue;
		std::string httpsSup = s.Get( "https_support" ) ? s.Get( "https_support" )->AsString() : "optional";
		CdnServer srv;
		srv.host = host;
		srv.useHttps = ( httpsSup != "unavailable" );
		outServers.push_back( srv );
	}
	return !outServers.empty();
}

static bool FetchCmWebSocketEndpoints(
	const WorkshopJni::HttpProxyConfig &proxy,
	std::vector<std::pair<std::string, int>> &outEndpoints,
	std::string &outError )
{
	outEndpoints.clear();
	JsonValue root;
	if ( !SteamApiGetJson(
		"https://api.steampowered.com/ISteamDirectory/GetCMListForConnect/v1/?cmtype=websockets&realm=1&maxcount=10",
		proxy, root, outError ) )
	{
		return false;
	}

	const JsonValue *resp = root.Get( "response" );
	const JsonValue *arr = resp ? resp->Get( "serverlist" ) : nullptr;
	if ( !arr || arr->type != JsonValue::kArray )
	{
		outError = "No Steam CM servers returned";
		return false;
	}

	for ( const auto &s : arr->arrVal )
	{
		std::string ep = s.Get( "endpoint" ) ? s.Get( "endpoint" )->AsString() : "";
		size_t colon = ep.rfind( ':' );
		if ( colon == std::string::npos ) continue;
		std::string host = ep.substr( 0, colon );
		int port = atoi( ep.substr( colon + 1 ).c_str() );
		if ( !host.empty() && port > 0 )
		{
			outEndpoints.push_back( { host, port } );
		}
	}
	return !outEndpoints.empty();
}

static bool TryCmLogonAndFetch(
	const SteamAuthState &auth,
	bool useAnonymous,
	bool useIndividualZeroSteamId,
	const std::string &tokenToSend,
	bool needDepotKey,
	uint32_t appId,
	uint32_t depotId,
	uint64_t manifestId,
	const std::vector<std::pair<std::string, int>> &endpoints,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::atomic<bool> &cancelFlag,
	uint8_t outDepotKey[32],
	uint64_t &outManifestRequestCode,
	uint32_t &outCellId,
	int32_t &outLogonEResult,
	std::string &outError )
{
	outLogonEResult = 0;

	WorkshopJni::CWebSocketClient ws;
	bool connected = false;
	for ( size_t i = 0; i < endpoints.size() && i < 4; ++i )
	{
		if ( cancelFlag.load() ) { outError = "Cancelled"; return false; }
		if ( ws.Connect( endpoints[i].first, endpoints[i].second, "/cmsocket/", proxy, 15000, outError ) )
		{
			connected = true;
			break;
		}
	}
	if ( !connected )
		return false;

	// 1. Send CMsgClientLogon with persistent client fields so Steam does not revoke the token on disconnect
	ProtoWriter logonPw;
	logonPw.WriteVarint( 1, 65580 );             // protocol_version
	logonPw.WriteVarint( 3, 0 );                 // cell_id
	logonPw.WriteVarint( 5, 1771 );              // client_package_version
	logonPw.WriteString( 6, "english" );         // client_language
	logonPw.WriteVarint( 7, 16 );                // client_os_type (Linux)
	logonPw.WriteVarint( 8, 1 );                 // should_remember_password = true
	logonPw.WriteVarint( 22, 0x484C3241u );      // login_id (stable instance id)
	logonPw.WriteString( 96, "HL2Android" );     // machine_name
	CmHeader logonHdr;
	if ( !useAnonymous && auth.loggedIn && !tokenToSend.empty() && auth.steamId != 0 )
	{
		// SteamKit2 uses SteamID(0, 1, Public, Individual) or full SteamID64
		logonHdr.steamId = useIndividualZeroSteamId
			? ( ( 1ull << 56 ) | ( 1ull << 52 ) | ( 1ull << 32 ) )
			: auth.steamId;
		if ( !auth.accountName.empty() )
			logonPw.WriteString( 50, auth.accountName ); // account_name
		logonPw.WriteString( 108, tokenToSend );         // access_token (JWT refresh_token)
	}
	else
	{
		// Anonymous SteamID: universe=1, type=10 (AnonUser), instance=0
		logonHdr.steamId = ( 1ull << 56 ) | ( 10ull << 52 );
	}

	std::vector<uint8_t> logonPkt = BuildCmPacket( kEMsgClientLogon, logonHdr, logonPw.Data() );
	if ( !ws.SendBinary( logonPkt.data(), logonPkt.size(), outError ) )
		return false;

	// 2. Wait for CMsgClientLogonResponse
	uint64_t sessionSteamId = logonHdr.steamId;
	int32_t sessionId = 0;
	bool loggedOn = false;
	for ( int attempt = 0; attempt < 20 && !loggedOn; ++attempt )
	{
		if ( cancelFlag.load() ) { outError = "Cancelled"; return false; }
		std::vector<uint8_t> frame;
		if ( !ws.RecvBinary( frame, 15000, outError ) )
			return false;
		std::vector<CmMessage> msgs;
		ParseCmPacket( frame.data(), frame.size(), msgs );
		for ( const auto &m : msgs )
		{
			if ( m.emsg == kEMsgClientLogonResponse )
			{
				int32_t eresult = 0;
				ProtoReader r( m.body.data(), m.body.size() );
				ProtoField f;
				while ( r.Next( f ) )
				{
					if ( f.field == 1 ) eresult = (int32_t)f.varintVal;
					else if ( f.field == 7 ) outCellId = (uint32_t)f.varintVal;
				}
				outLogonEResult = eresult;
				if ( eresult != 1 )
				{
					outError = "Steam CM logon failed (EResult=" + std::to_string( eresult ) + ")";
					ws.Close();
					return false;
				}
				sessionSteamId = m.header.steamId ? m.header.steamId : sessionSteamId;
				sessionId = m.header.sessionId;
				loggedOn = true;
				break;
			}
		}
	}
	if ( !loggedOn )
	{
		ws.Close();
		outError = "Timed out waiting for Steam CM logon";
		return false;
	}

	// 3. Request Depot Decryption Key (if needed) + Manifest Request Code
	const uint64_t kJobKey = 1001;
	const uint64_t kJobManifest = 1002;

	if ( needDepotKey )
	{
		ProtoWriter keyPw;
		keyPw.WriteVarint( 1, depotId );
		keyPw.WriteVarint( 2, appId );
		CmHeader keyHdr;
		keyHdr.steamId = sessionSteamId;
		keyHdr.sessionId = sessionId;
		keyHdr.jobSource = kJobKey;
		std::vector<uint8_t> keyPkt = BuildCmPacket( kEMsgClientGetDepotDecryptionKey, keyHdr, keyPw.Data() );
		if ( !ws.SendBinary( keyPkt.data(), keyPkt.size(), outError ) )
			return false;
	}

	ProtoWriter mrcPw;
	mrcPw.WriteVarint( 1, appId );
	mrcPw.WriteVarint( 2, depotId );
	mrcPw.WriteVarint( 3, manifestId );
	CmHeader mrcHdr;
	mrcHdr.steamId = sessionSteamId;
	mrcHdr.sessionId = sessionId;
	mrcHdr.jobSource = kJobManifest;
	mrcHdr.targetJobName = "ContentServerDirectory.GetManifestRequestCode#1";
	std::vector<uint8_t> mrcPkt = BuildCmPacket( kEMsgServiceMethodCallFromClient, mrcHdr, mrcPw.Data() );
	if ( !ws.SendBinary( mrcPkt.data(), mrcPkt.size(), outError ) )
		return false;

	bool gotKey = !needDepotKey;
	bool gotMrc = false;
	for ( int attempt = 0; attempt < 30 && ( !gotKey || !gotMrc ); ++attempt )
	{
		if ( cancelFlag.load() ) { outError = "Cancelled"; ws.Close(); return false; }
		std::vector<uint8_t> frame;
		if ( !ws.RecvBinary( frame, 15000, outError ) )
			break;
		std::vector<CmMessage> msgs;
		ParseCmPacket( frame.data(), frame.size(), msgs );
		for ( const auto &m : msgs )
		{
			if ( m.emsg == kEMsgClientGetDepotDecryptionKeyResponse )
			{
				int32_t eresult = 0;
				ProtoReader r( m.body.data(), m.body.size() );
				ProtoField f;
				while ( r.Next( f ) )
				{
					if ( f.field == 1 ) eresult = (int32_t)f.varintVal;
					else if ( f.field == 3 && f.bytesPtr && f.bytesLen == 32 )
					{
						memcpy( outDepotKey, f.bytesPtr, 32 );
						gotKey = true;
					}
				}
				if ( eresult != 1 && !gotKey )
				{
					outError = "Depot key denied (EResult=" + std::to_string( eresult )
						+ "). Make sure your logged-in Steam account owns Half-Life 2.";
					ws.Close();
					return false;
				}
			}
			else if ( m.emsg == kEMsgServiceMethodResponse && m.header.jobTarget == kJobManifest )
			{
				ProtoReader r( m.body.data(), m.body.size() );
				ProtoField f;
				while ( r.Next( f ) )
				{
					if ( f.field == 1 ) outManifestRequestCode = f.varintVal;
				}
				if ( m.header.eresult != 0 && m.header.eresult != 1 )
				{
					outError = "Steam CM denied manifest request code (EResult=" + std::to_string( m.header.eresult ) + ")";
				}
				gotMrc = true;
			}
		}
	}

	ws.Close();

	if ( !gotKey )
	{
		if ( outError.empty() ) outError = "Did not receive Depot decryption key from Steam CM";
		return false;
	}
	if ( outManifestRequestCode == 0 )
	{
		if ( outError.empty() ) outError = "Steam CM returned empty manifest request code (login required)";
		return false;
	}
	return true;
}

static bool FetchDepotKeyAndManifestCodeViaCM(
	SteamAuthState &ioAuth,
	bool needDepotKey,
	uint32_t appId,
	uint32_t depotId,
	uint64_t manifestId,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::atomic<bool> &cancelFlag,
	uint8_t outDepotKey[32],
	uint64_t &outManifestRequestCode,
	uint32_t &outCellId,
	std::string &outError )
{
	if ( needDepotKey ) memset( outDepotKey, 0, 32 );
	outManifestRequestCode = 0;
	outCellId = 0;

	std::vector<std::pair<std::string, int>> endpoints;
	if ( !FetchCmWebSocketEndpoints( proxy, endpoints, outError ) )
		return false;

	int32_t logonRes = 0;

	// Attempt 1: Logged-in refresh_token with standard SteamID(0, 1, Public, Individual)
	if ( ioAuth.loggedIn && !ioAuth.refreshToken.empty() )
	{
		if ( TryCmLogonAndFetch( ioAuth, false, true, ioAuth.refreshToken, needDepotKey,
			appId, depotId, manifestId, endpoints, proxy, cancelFlag,
			outDepotKey, outManifestRequestCode, outCellId, logonRes, outError ) )
		{
			return true;
		}
		if ( cancelFlag.load() ) return false;

		// Attempt 2: Retry with full SteamID64 if EResult=5 or similar
		if ( logonRes == 5 || logonRes == 2 )
		{
			if ( TryCmLogonAndFetch( ioAuth, false, false, ioAuth.refreshToken, needDepotKey,
				appId, depotId, manifestId, endpoints, proxy, cancelFlag,
				outDepotKey, outManifestRequestCode, outCellId, logonRes, outError ) )
			{
				return true;
			}
			if ( cancelFlag.load() ) return false;
		}

		// Attempt 3: Refresh access_token and retry once
		if ( logonRes == 5 )
		{
			std::string refErr;
			if ( RefreshAccessToken( ioAuth, proxy, refErr ) && !ioAuth.accessToken.empty() )
			{
				if ( TryCmLogonAndFetch( ioAuth, false, true, ioAuth.accessToken, needDepotKey,
					appId, depotId, manifestId, endpoints, proxy, cancelFlag,
					outDepotKey, outManifestRequestCode, outCellId, logonRes, outError ) )
				{
					return true;
				}
			}
		}
	}

	// Attempt 4: Anonymous CM fallback (works for many public Workshop manifests)
	std::string anonErr;
	int32_t anonRes = 0;
	if ( TryCmLogonAndFetch( ioAuth, true, false, "", needDepotKey,
		appId, depotId, manifestId, endpoints, proxy, cancelFlag,
		outDepotKey, outManifestRequestCode, outCellId, anonRes, anonErr ) )
	{
		return true;
	}

	if ( logonRes == 5 )
	{
		outError = "Steam CM logon failed (EResult=5: token expired/revoked). Please re-login in Tab 3.";
	}
	else if ( outError.empty() )
	{
		outError = anonErr;
	}
	return false;
}

bool DownloadWorkshopItem(
	SteamAuthState &ioAuth,
	const WorkshopItem &inItem,
	const std::string &destDir,
	const WorkshopJni::HttpProxyConfig &proxy,
	std::atomic<bool> &cancelFlag,
	DownloadProgressFn progressCb,
	std::vector<std::string> &outWrittenFiles,
	std::string &outError )
{
	outWrittenFiles.clear();

	auto Report = [&]( const std::string &stage, uint64_t done, uint64_t total, int cDone, int cTotal )
	{
		if ( progressCb )
		{
			DownloadProgress p;
			p.stage = stage;
			p.bytesDone = done;
			p.bytesTotal = total;
			p.chunksDone = cDone;
			p.chunksTotal = cTotal;
			progressCb( p );
		}
	};

	if ( !MakeDirsRecursive( destDir ) )
	{
		outError = "Failed to create workshop directory: " + destDir;
		return false;
	}

	// Ensure we have full item metadata (especially hcontent_file / file_url)
	WorkshopItem item = inItem;
	if ( item.hcontentFile == 0 && item.fileUrl.empty() && item.publishedFileId != 0 )
	{
		Report( "Fetching Workshop item metadata...", 0, 0, 0, 0 );
		std::vector<WorkshopItem> details;
		if ( !GetPublishedFileDetails( { item.publishedFileId }, proxy, details, outError ) || details.empty() )
		{
			if ( outError.empty() ) outError = "Workshop item not found";
			return false;
		}
		item = details[0];
	}

	// Path A: Legacy direct file_url download (older UGC)
	if ( item.hcontentFile == 0 && !item.fileUrl.empty() )
	{
		Report( "Downloading legacy UGC file...", 0, item.fileSize, 0, 1 );
		WorkshopJni::HttpResponse resp;
		auto httpProg = [&]( uint64_t done, uint64_t total ) -> bool
		{
			Report( "Downloading UGC...", done, total > 0 ? total : item.fileSize, 0, 1 );
			return !cancelFlag.load();
		};
		if ( !WorkshopJni::HttpRequest( "GET", item.fileUrl, {}, nullptr, 0, proxy, resp, httpProg, 60000 ) )
		{
			outError = resp.error;
			return false;
		}
		if ( resp.statusCode < 200 || resp.statusCode >= 300 || resp.body.empty() )
		{
			outError = "Legacy UGC HTTP " + std::to_string( resp.statusCode );
			return false;
		}

		std::string fname = SanitizeRelativePath( item.filename );
		if ( fname.empty() ) fname = "workshop_" + std::to_string( item.publishedFileId ) + ".vpk";
		size_t slash = fname.rfind( '/' );
		if ( slash != std::string::npos ) fname = fname.substr( slash + 1 );

		std::string outPath = destDir + "/" + fname;
		FILE *fp = fopen( outPath.c_str(), "wb" );
		if ( !fp )
		{
			outError = "Failed to write " + outPath;
			return false;
		}
		fwrite( resp.body.data(), 1, resp.body.size(), fp );
		fclose( fp );
		outWrittenFiles.push_back( fname );
		Report( "Completed", resp.body.size(), resp.body.size(), 1, 1 );
		return true;
	}

	// Path B: Modern SteamPipe UGC (HL2 20th Anniversary standard)
	if ( item.hcontentFile == 0 )
	{
		outError = "Item has neither hcontent_file nor file_url";
		return false;
	}

	uint32_t appId = ( item.appId != 0 ) ? item.appId : kHL2AppId;
	uint32_t depotId = appId;

	uint8_t depotKey[32];
	memset( depotKey, 0, sizeof( depotKey ) );
	bool hasCachedKey = ( depotId == kHL2AppId ) && FromHex( ioAuth.cachedDepotKey220Hex, depotKey, 32 );
	uint64_t manifestCode = 0;
	uint32_t cellId = 0;

	// Request manifest_request_code (and Depot 220 AES key if not yet cached) via Steam CM.
	// Note: GetManifestRequestCode is a Steam CM RPC (not a public HTTP Web API endpoint),
	// and SteamPipe CDN requires a valid manifest_request_code (otherwise returns HTTP 401).
	Report( "Connecting to Steam CM...", 0, item.fileSize, 0, 0 );
	std::string cmErr;
	if ( !FetchDepotKeyAndManifestCodeViaCM(
		ioAuth, !hasCachedKey, appId, depotId, item.hcontentFile, proxy, cancelFlag,
		depotKey, manifestCode, cellId, cmErr ) )
	{
		outError = cmErr.empty() ? "Failed to obtain SteamPipe manifest code (please login to Steam in Tab 3)" : cmErr;
		return false;
	}
	if ( !hasCachedKey && depotId == kHL2AppId )
	{
		ioAuth.cachedDepotKey220Hex = ToHexLower( depotKey, 32 );
	}

	if ( cancelFlag.load() ) { outError = "Cancelled"; return false; }

	Report( "Querying SteamPipe CDN servers...", 0, item.fileSize, 0, 0 );
	std::vector<CdnServer> servers;
	if ( !FetchSteamPipeCdnServers( cellId, proxy, servers, outError ) )
		return false;

	// Download manifest from CDN
	Report( "Downloading depot manifest...", 0, item.fileSize, 0, 0 );
	WorkshopJni::HttpResponse manifestResp;
	size_t activeServerIdx = 0;
	bool gotManifest = false;
	for ( size_t i = 0; i < servers.size() && i < 6; ++i )
	{
		if ( cancelFlag.load() ) { outError = "Cancelled"; return false; }
		std::string scheme = servers[i].useHttps ? "https://" : "http://";
		std::string mUrl = scheme + servers[i].host + "/depot/" + std::to_string( depotId )
			+ "/manifest/" + std::to_string( item.hcontentFile ) + "/5";
		if ( manifestCode != 0 )
		{
			mUrl += "/" + std::to_string( manifestCode );
		}
		if ( WorkshopJni::HttpRequest( "GET", mUrl, {}, nullptr, 0, proxy, manifestResp, nullptr, 30000 )
			&& manifestResp.statusCode == 200 && !manifestResp.body.empty() )
		{
			activeServerIdx = i;
			gotManifest = true;
			break;
		}
	}
	if ( !gotManifest )
	{
		outError = "Failed to download SteamPipe manifest (HTTP " + std::to_string( manifestResp.statusCode ) + ")";
		return false;
	}

	std::vector<ManifestFile> files;
	if ( !ParseSteamManifest( manifestResp.body.data(), manifestResp.body.size(), depotKey, files, outError ) )
		return false;

	int totalChunks = 0;
	uint64_t totalBytes = 0;
	for ( const auto &f : files )
	{
		if ( ( f.flags & 0x40 ) != 0 ) continue; // directory flag
		totalChunks += (int)f.chunks.size();
		totalBytes += f.size;
	}
	if ( totalBytes == 0 ) totalBytes = item.fileSize;

	int doneChunks = 0;
	uint64_t doneBytes = 0;

	for ( const auto &mf : files )
	{
		if ( cancelFlag.load() ) { outError = "Cancelled"; return false; }

		std::string relPath = SanitizeRelativePath( mf.filename );
		if ( relPath.empty() ) continue;
		std::string fullPath = destDir + "/" + relPath;

		if ( ( mf.flags & 0x40 ) != 0 ) // Directory entry
		{
			MakeDirsRecursive( fullPath );
			continue;
		}

		size_t lastSlash = fullPath.rfind( '/' );
		if ( lastSlash != std::string::npos )
		{
			MakeDirsRecursive( fullPath.substr( 0, lastSlash ) );
		}

		FILE *fp = fopen( fullPath.c_str(), "wb" );
		if ( !fp )
		{
			outError = "Failed to create file: " + fullPath;
			return false;
		}

		// Sort chunks by offset so writes are sequential
		std::vector<ManifestChunk> chunks = mf.chunks;
		std::sort( chunks.begin(), chunks.end(), []( const ManifestChunk &a, const ManifestChunk &b )
		{
			return a.offset < b.offset;
		} );

		for ( const auto &ch : chunks )
		{
			if ( cancelFlag.load() )
			{
				fclose( fp );
				outError = "Cancelled";
				return false;
			}

			std::string shaHex = ToHexLower( ch.sha, 20 );
			Report( "Downloading " + relPath + "...", doneBytes, totalBytes, doneChunks, totalChunks );

			WorkshopJni::HttpResponse chunkResp;
			bool gotChunk = false;
			for ( size_t attempt = 0; attempt < 3 && !gotChunk; ++attempt )
			{
				const CdnServer &srv = servers[( activeServerIdx + attempt ) % servers.size()];
				std::string scheme = srv.useHttps ? "https://" : "http://";
				std::string cUrl = scheme + srv.host + "/depot/" + std::to_string( depotId ) + "/chunk/" + shaHex;
				if ( WorkshopJni::HttpRequest( "GET", cUrl, {}, nullptr, 0, proxy, chunkResp, nullptr, 45000 )
					&& chunkResp.statusCode == 200 && !chunkResp.body.empty() )
				{
					gotChunk = true;
				}
			}

			if ( !gotChunk )
			{
				fclose( fp );
				outError = "Failed to download chunk " + shaHex;
				return false;
			}

			std::vector<uint8_t> decrypted;
			if ( !WorkshopJni::SteamSymmetricDecrypt( depotKey, chunkResp.body.data(), chunkResp.body.size(), decrypted, outError ) )
			{
				fclose( fp );
				return false;
			}

			std::vector<uint8_t> plain;
			if ( !WorkshopJni::DecompressSteamChunk( decrypted.data(), decrypted.size(), ch.cbOriginal, plain, outError ) )
			{
				fclose( fp );
				return false;
			}

			fseeko( fp, (off_t)ch.offset, SEEK_SET );
			if ( !plain.empty() && fwrite( plain.data(), 1, plain.size(), fp ) != plain.size() )
			{
				fclose( fp );
				outError = "Disk write error on " + relPath;
				return false;
			}

			doneChunks++;
			doneBytes += plain.size();
			Report( "Downloading " + relPath + "...", doneBytes, totalBytes, doneChunks, totalChunks );
		}

		fclose( fp );
		outWrittenFiles.push_back( relPath );
	}

	Report( "Installed", totalBytes, totalBytes, totalChunks, totalChunks );
	return true;
}

} // namespace WorkshopSteam
