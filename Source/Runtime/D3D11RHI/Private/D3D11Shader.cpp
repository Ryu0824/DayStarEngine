#include "D3D11RHIPrivate.h"

FRHIShader* FD3D11DynamicRHI::RHICreateShader(ERHIShaderStage Stage, const DCHAR* File, const char* Entry)
{
	State.Require();

	if (!File || !*File || !Entry || !*Entry || (Stage != ERHIShaderStage::Vertex && Stage != ERHIShaderStage::Pixel))
		throw std::invalid_argument("Invalid shader description");

	auto Shader = std::make_unique<FD3D11Shader>(State, Stage);

	UINT Flags = D3DCOMPILE_ENABLE_STRICTNESS;
#ifndef NDEBUG
	Flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#else
	Flags |= D3DCOMPILE_OPTIMIZATION_LEVEL3;
#endif
	ComPtr<ID3DBlob> Errors;
	const HRESULT Compiled = D3DCompileFromFile(File, nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, Entry,
		Stage == ERHIShaderStage::Vertex ? "vs_5_0" : "ps_5_0", Flags, 0,
		Shader->Bytecode.GetAddressOf(), Errors.GetAddressOf());

	if (Errors || FAILED(Compiled))
	{
		const FLogCategoryBase Category(DTEXT("D3D11Shader"));
		const ELogVerbosity::Type Level = FAILED(Compiled) ? ELogVerbosity::Error : ELogVerbosity::Warning;
		DS_LOG(Category, Level,
			DTEXT("Shader file: %s; entry: %hs"), File, Entry);

		if (Errors)
		{
			const std::string Text(static_cast<const char*>(Errors->GetBufferPointer()), Errors->GetBufferSize());
			DS_LOG(Category, Level, DTEXT("%hs"), Text.c_str());
		}
	}

	if (!State.Check(Compiled, DTEXT("D3DCompileFromFile")))
		return nullptr;

	const void* Bytes = Shader->Bytecode->GetBufferPointer();
	const SIZE_T Size = Shader->Bytecode->GetBufferSize();
	const HRESULT Created = Stage == ERHIShaderStage::Vertex
		? State.Device->CreateVertexShader(Bytes, Size, nullptr, Shader->Vertex.GetAddressOf())
		: State.Device->CreatePixelShader(Bytes, Size, nullptr, Shader->Pixel.GetAddressOf());

	if (!State.Check(Created, DTEXT("CreateShader")))
		return nullptr;
	if (Stage == ERHIShaderStage::Pixel)
		Shader->Bytecode.Reset();

	++State.ShaderCreations;
	return Shader.release();
}