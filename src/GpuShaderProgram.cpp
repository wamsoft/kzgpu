//---------------------------------------------------------------------------
// kzgpu: シェーダープログラムの中核
//---------------------------------------------------------------------------
#include "GpuShaderProgram.h"
#include "GpuShaderLibrary.h"
#include "GpuHost.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace TVPGpu {

namespace {
//! 行列の列数・行数 (行列でなければ false)
bool MatrixShape( UniformType t, uint32_t& cols, uint32_t& rows )
{
	switch( t ) {
	case UniformType::Mat2:   cols = 2; rows = 2; return true;
	case UniformType::Mat3:   cols = 3; rows = 3; return true;
	case UniformType::Mat4:   cols = 4; rows = 4; return true;
	case UniformType::Mat2x3: cols = 2; rows = 3; return true;
	case UniformType::Mat2x4: cols = 2; rows = 4; return true;
	case UniformType::Mat3x2: cols = 3; rows = 2; return true;
	case UniformType::Mat3x4: cols = 3; rows = 4; return true;
	case UniformType::Mat4x2: cols = 4; rows = 2; return true;
	case UniformType::Mat4x3: cols = 4; rows = 3; return true;
	default: return false;
	}
}
} // namespace

bool ShaderProgram::Init( Device* dev, const ProgramBinary& bin, std::string* error )
{
	Prog = dev->CreateProgram( bin, error );
	if( !Prog ) return false;
	const ShaderReflection& r = Prog->Reflection();
	Block[0].assign( r.blockSize[0], 0 );
	Block[1].assign( r.blockSize[1], 0 );
	return true;
}

std::unique_ptr<ShaderProgram> ShaderProgram::FromSource( Device* dev, const std::string& vs, const std::string& fs, std::string* error )
{
	ShaderLibrary& lib = ShaderLibrary::Instance();
	lib.LoadUserPacks();
	const uint64_t key = ShaderProgramKey( vs, fs );
	ProgramBinary bin;
	if( !lib.Find( key, bin ) ) {
		std::string where = lib.CollectMissing( key, vs, fs );
		if( error ) {
			*error = Format( "no precompiled shader for this source (key={:016x})", key );
			if( !where.empty() ) *error += ", source written to " + where;
			else *error += ". Set a collect folder and convert it with gpushaderc.py";
		}
		return nullptr;
	}
	std::unique_ptr<ShaderProgram> p( new ShaderProgram() );
	if( !p->Init( dev, bin, error ) ) return nullptr;
	return p;
}

std::unique_ptr<ShaderProgram> ShaderProgram::FromBuiltin( Device* dev, const char* name, std::string* error )
{
	const char* vs = ShaderLibrary::BuiltinSource( name, ShaderStage::Vertex );
	const char* fs = ShaderLibrary::BuiltinSource( name, ShaderStage::Fragment );
	if( !vs || !fs ) {
		if( error ) *error = std::string( "unknown builtin shader: " ) + name;
		return nullptr;
	}
	return FromSource( dev, vs, fs, error );
}

bool ShaderProgram::SetUniformFloats( const char* name, const float* v, uint32_t count )
{
	if( !Prog ) return false;
	bool found = false;
	for( const auto& u : Prog->Reflection().uniforms ) {
		if( u.name != name ) continue;
		std::vector<uint8_t>& blk = Block[(int)u.stage];
		uint32_t cols, rows;
		if( MatrixShape( u.type, cols, rows ) ) {
			const uint32_t stride = u.matrixStride ? u.matrixStride : 16;
			for( uint32_t c = 0; c < cols; c++ )
				for( uint32_t r = 0; r < rows && c * rows + r < count; r++ )
					if( u.offset + stride * c + r * 4 + 4 <= blk.size() )
						memcpy( blk.data() + u.offset + stride * c + r * 4, &v[c * rows + r], 4 );
		} else {
			const uint32_t comps = UniformComponentCount( u.type );
			const uint32_t elems = u.arrayCount ? u.arrayCount : 1;
			const uint32_t stride = u.arrayStride ? u.arrayStride : comps * 4;
			for( uint32_t e = 0; e < elems && e * comps < count; e++ ) {
				const uint32_t n = std::min( comps, count - e * comps );
				const size_t off = u.offset + (size_t)e * stride;
				if( off + n * 4 > blk.size() ) break;
				memcpy( blk.data() + off, v + e * comps, n * 4 );
			}
		}
		found = true;
	}
	return found;
}

bool ShaderProgram::SetUniformInts( const char* name, const int32_t* v, uint32_t count )
{
	if( !Prog ) return false;
	bool found = false;
	for( const auto& u : Prog->Reflection().uniforms ) {
		if( u.name != name ) continue;
		std::vector<uint8_t>& blk = Block[(int)u.stage];
		const uint32_t comps = UniformComponentCount( u.type );
		const uint32_t elems = u.arrayCount ? u.arrayCount : 1;
		const uint32_t stride = u.arrayStride ? u.arrayStride : comps * 4;
		for( uint32_t e = 0; e < elems && e * comps < count; e++ ) {
			const uint32_t n = std::min( comps, count - e * comps );
			const size_t off = u.offset + (size_t)e * stride;
			if( off + n * 4 > blk.size() ) break;
			memcpy( blk.data() + off, v + e * comps, n * 4 );
		}
		found = true;
	}
	return found;
}

bool ShaderProgram::HasUniform( const char* name ) const
{
	if( !Prog ) return false;
	for( const auto& u : Prog->Reflection().uniforms ) if( u.name == name ) return true;
	return false;
}

void ShaderProgram::Apply( DrawCall& dc ) const
{
	dc.state.program = Prog.get();
	for( int s = 0; s < 2; s++ ) {
		dc.uniforms[s] = Block[s].empty() ? nullptr : Block[s].data();
		dc.uniformSize[s] = (uint32_t)Block[s].size();
	}
}

} // namespace TVPGpu
