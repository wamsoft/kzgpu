//---------------------------------------------------------------------------
// gpushaderc.py のシェーダーパック (.kzgs / builtin の .inc) を読む、ヘッダーだけの小さな読み込み部
//
// プラグインが自分のシェーダーを SDL_GPU で使うためのもの (本体の型に依存しない。このファイルを
// プラグインへ写して使ってよい)。doc/CanvasGPU.md «プラグインへ GPU を渡す口»。
//
//   作り方 (プラグインのビルド):
//     gpushaderc.py builtin --raw -o MyShaders.inc shaders.json                    (SPIR-V。ソースも入る)
//     gpushaderc.py builtin --raw --target dxil --symbol MyShaderPackDXIL -o MyShadersDXIL.inc shaders.json
//     gpushaderc.py builtin --raw --target msl --symbol MyShaderPackMSL -o MyShadersMSL.inc shaders.json
//   使い方:
//     tvpgpu::ShaderPack pack;
//     pack.Open(TVPGpuBuiltinShaderPack, TVPGpuBuiltinShaderPackSize);
//     const tvpgpu::ShaderPack::Entry* e = pack.Find(tvpgpu::ProgramKey(vsSource, fsSource));
//     // e->vs / e->fs を SDL_CreateGPUShader の code に、e->vsCounts / e->fsCounts を num_* に渡す
//
// パックの形式 (gpushaderc.py write_pack と同じ):
//   "KZGS" u32 version(=2) u32 format(1=SPIR-V 2=機種専用 3=DXIL 4=MSL) u32 count
//   count 回: u64 key, (u32 len, bytes) x 3 (頂点コード / フラグメントコード / リフレクション)
// リフレクションは行ごとのテキスト。--raw で作ったパックには stage ごとの数の行
//   C <v|f> <samplers> <storage_textures> <storage_buffers> <uniform_buffers>
// がある。
//---------------------------------------------------------------------------
#ifndef GpuShaderPackH
#define GpuShaderPackH

#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <vector>

namespace tvpgpu {

//! パックのキー: (頂点 + "\0" + フラグメント) を UTF-8 で FNV-1a 64bit。
//! テキストは先頭の BOM を除き、CRLF を LF にそろえてからハッシュする (gpushaderc.py と同じ)
inline uint64_t ProgramKey( const char* vs, const char* fs )
{
	uint64_t h = 0xCBF29CE484222325ull;
	auto feed = [&h]( const char* s ) {
		const unsigned char* p = (const unsigned char*)s;
		if( p[0] == 0xEF && p[1] == 0xBB && p[2] == 0xBF ) p += 3;
		for( ; *p; p++ ) {
			if( p[0] == '\r' && p[1] == '\n' ) continue;
			h ^= *p;
			h *= 0x100000001B3ull;
		}
	};
	feed( vs );
	h ^= 0; h *= 0x100000001B3ull;   // 区切りの "\0"
	feed( fs );
	return h;
}

class ShaderPack {
public:
	//! SDL_CreateGPUShader に渡す数
	struct Counts { uint32_t samplers = 0, storageTextures = 0, storageBuffers = 0, uniformBuffers = 0; };
	struct Entry {
		uint64_t key = 0;
		const uint8_t* vs = nullptr; uint32_t vsSize = 0;
		const uint8_t* fs = nullptr; uint32_t fsSize = 0;
		const char* reflection = nullptr; uint32_t reflectionSize = 0;
		Counts vsCounts, fsCounts;
	};
	//! Msl のコードは MSL のソース (UTF-8、終端の 0 無し)。エントリポイントは main0
	enum Format : uint32_t { Spirv = 1, Private = 2, Dxil = 3, Msl = 4 };

	//! data はこのオブジェクトより長く生きること (コピーしない)
	bool Open( const void* data, size_t size )
	{
		Entries.clear();
		const uint8_t* p = (const uint8_t*)data;
		const uint8_t* end = p + size;
		if( size < 16 || memcmp( p, "KZGS", 4 ) != 0 ) return false;
		uint32_t version = U32( p + 4 ), count = U32( p + 12 );
		PackFormat = U32( p + 8 );
		if( version != 2 ) return false;
		p += 16;
		for( uint32_t i = 0; i < count; i++ ) {
			if( end - p < 8 ) return false;
			Entry e;
			memcpy( &e.key, p, 8 ); p += 8;
			const uint8_t* blob[3]; uint32_t len[3];
			for( int b = 0; b < 3; b++ ) {
				if( end - p < 4 ) return false;
				len[b] = U32( p ); p += 4;
				if( (size_t)( end - p ) < len[b] ) return false;
				blob[b] = p; p += len[b];
			}
			e.vs = blob[0]; e.vsSize = len[0];
			e.fs = blob[1]; e.fsSize = len[1];
			e.reflection = (const char*)blob[2]; e.reflectionSize = len[2];
			ParseCounts( e );
			Entries.push_back( e );
		}
		return true;
	}

	uint32_t GetFormat() const { return PackFormat; }
	const std::vector<Entry>& GetEntries() const { return Entries; }
	const Entry* Find( uint64_t key ) const
	{
		for( const Entry& e : Entries ) if( e.key == key ) return &e;
		return nullptr;
	}

private:
	std::vector<Entry> Entries;
	uint32_t PackFormat = 0;

	static uint32_t U32( const uint8_t* p ) { uint32_t v; memcpy( &v, p, 4 ); return v; }

	static void ParseCounts( Entry& e )
	{
		const char* p = e.reflection;
		const char* end = p + e.reflectionSize;
		while( p < end ) {
			const char* nl = (const char*)memchr( p, '\n', end - p );
			if( !nl ) nl = end;
			if( nl - p > 4 && p[0] == 'C' && p[1] == ' ' && ( p[2] == 'v' || p[2] == 'f' ) ) {
				Counts& c = p[2] == 'v' ? e.vsCounts : e.fsCounts;
				char* q = (char*)p + 3;
				c.samplers = (uint32_t)strtoul( q, &q, 10 );
				c.storageTextures = (uint32_t)strtoul( q, &q, 10 );
				c.storageBuffers = (uint32_t)strtoul( q, &q, 10 );
				c.uniformBuffers = (uint32_t)strtoul( q, &q, 10 );
			}
			p = nl + 1;
		}
	}
};

} // namespace tvpgpu

#endif
