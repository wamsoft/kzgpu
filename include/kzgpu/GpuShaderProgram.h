//---------------------------------------------------------------------------
// kzgpu: シェーダープログラムの中核
//
// 変換済みパック (ShaderLibrary) から引いた Program と、stage ごとの uniform ブロック
// (std140) を持つ。スクリプトの値から書く処理は各エンジンがこの上に載せる
// (吉里吉里なら tTJSVariant、ほかのエンジンならそのスクリプト言語の値)。
//---------------------------------------------------------------------------
#ifndef KZGPU_GpuShaderProgramH
#define KZGPU_GpuShaderProgramH

#include "GpuDevice.h"
#include <memory>
#include <string>
#include <vector>

namespace TVPGpu {

class ShaderProgram {
public:
	//! ソースのハッシュでパックを引いて作る。見つからなければ収集フォルダへ書き出して nullptr (error に理由)
	static std::unique_ptr<ShaderProgram> FromSource( Device* dev, const std::string& vsUtf8, const std::string& fsUtf8, std::string* error );
	//! 組み込みシェーダー ("default" / "fill" / "mesh2d" ...) から作る
	static std::unique_ptr<ShaderProgram> FromBuiltin( Device* dev, const char* name, std::string* error );

	Program* GetProgram() const { return Prog.get(); }
	const ShaderReflection& Reflection() const { return Prog->Reflection(); }
	const std::vector<uint8_t>& GetBlock( ShaderStage s ) const { return Block[(int)s]; }
	std::vector<uint8_t>& GetBlock( ShaderStage s ) { return Block[(int)s]; }

	//! float の uniform を書く (行列は列ごとに並べた値。配列は要素を詰めて渡す)。見つからなければ false
	bool SetUniformFloats( const char* name, const float* v, uint32_t count );
	//! int / uint / bool の uniform を書く
	bool SetUniformInts( const char* name, const int32_t* v, uint32_t count );
	bool HasUniform( const char* name ) const;

	//! DrawCall の program / uniform ブロックを埋める
	void Apply( DrawCall& dc ) const;

private:
	std::unique_ptr<Program> Prog;
	std::vector<uint8_t> Block[2];
	bool Init( Device* dev, const ProgramBinary& bin, std::string* error );
};

} // namespace TVPGpu

#endif
