#pragma once
#include "RHIAPI.h"
#include "MISC/AssertionMacros.h"
#include <atomic>

class RHI_API FRHIResource
{
public:
	FRHIResource() : RefCount(0) {};
	virtual ~FRHIResource() = default;

	uint32 AddRef()const { return ++RefCount; }
	uint32 Release() const
	{
		uint32 Refs = --RefCount;
		if (Refs == 0) { delete this; }
		return Refs;
	}
	uint32 GetRefCount() const { return RefCount; }

private:
	mutable std::atomic<uint32> RefCount;
};

class RHI_API FRHIVertexBuffer : public FRHIResource
{
public:
	FRHIVertexBuffer(uint32 InSize, uint32 InUsage)
		:Size(InSize), Usage(InUsage) {
	}

	uint32 GetSize()const { return Size; }
	uint32 GetUsage() const { return Usage; }

private:
	uint32 Size;
	uint32 Usage;
};

class RHI_API FRHIUniformBuffer : public FRHIResource
{
	uint32 Size;
public:
	static constexpr bool ValidSize(uint32 Bytes) noexcept
	{
		return Bytes && Bytes <= 65536 && Bytes % 16 == 0;
	}

	explicit FRHIUniformBuffer(uint32 Bytes)
		:Size(Bytes)
	{ }

	uint32 GetSize() const noexcept
	{
		return Size;
	}
};

enum class ERHIShaderStage : uint8
{
	Vertex,
	Pixel
};
class RHI_API FRHIShader : public FRHIResource
{
public:
	explicit FRHIShader(ERHIShaderStage InStage)
		:Stage(InStage)
	{
	}

	ERHIShaderStage GetState() const noexcept
	{
		return Stage;
	}
private:
	ERHIShaderStage Stage;
};

enum class ERHIPrimitiveType : uint8
{
	TriangleList,
	TriangleStrip,
	LineList
};

enum class ERHIVertexSemantic : uint8
{
	Position,
	Color
};

enum  class ERHIVertexFormat : uint8
{
	Float2,
	Float3,
	Float4
};

struct FRHIVertexElement
{
	ERHIVertexSemantic Semantic;
	ERHIVertexFormat Format;
	uint32 Offset;
};

enum class ERHIIndexFormat : uint8
{
	UInt16,
	UInt32
};

struct FRHIIndexBufferDesc
{
	uint32 IndexCount = 0;
	ERHIIndexFormat Format = ERHIIndexFormat::UInt16;

	constexpr uint32 Stride() const noexcept
	{
		return Format == ERHIIndexFormat::UInt16 ? 2u : Format == ERHIIndexFormat::UInt32 ? 4u : 0u;
	}

	constexpr bool Valid(uint32 Bytes) const noexcept
	{
		return IndexCount && Stride() && uint64(IndexCount) * Stride() == Bytes;
	}

	constexpr bool Contains(uint32 First, uint32 Count) const noexcept
	{
		return Count && First <= IndexCount && Count <= IndexCount - First;
	}
};

class RHI_API FRHIIndexBuffer : public FRHIResource
{
	FRHIIndexBufferDesc Desc;
public:
	explicit FRHIIndexBuffer(FRHIIndexBufferDesc In) : Desc(In) {}
	uint32 GetIndexCount() const noexcept { return Desc.IndexCount; }
	ERHIIndexFormat GetFormat() const noexcept { return Desc.Format; }
};

enum class ERHICompareFunction :uint8
{
	Never,
	Less,
	Equal,
	LessEqual,
	Greater,
	NotEqual,
	GreaterEqual,
	Always
};

struct FRHIDepthStencilStateDesc
{
	bool DepthEnable = false;
	bool DepthWriteEnable = false;
	ERHICompareFunction DepthCompare = ERHICompareFunction::Less;
};

struct FRHIGraphicsPipelineDesc
{
	FRHIShader* VertexShader = nullptr;
	FRHIShader* PixelShader = nullptr;
	const FRHIVertexElement* Elements = nullptr;
	uint32 ElementCount = 0;
	uint32 VertexStride = 0;
	ERHIPrimitiveType PrimitiveType = ERHIPrimitiveType::TriangleList;
	FRHIDepthStencilStateDesc DepthStencil{};
};

class RHI_API FRHIGraphicsPipeline : public FRHIResource
{
public:
	explicit FRHIGraphicsPipeline(const FRHIGraphicsPipelineDesc& Desc)
		:Stride(Desc.VertexStride), Primitive(Desc.PrimitiveType)
	{
	}

	uint32 GetVertexStride() const noexcept
	{
		return Stride;
	}

	ERHIPrimitiveType GetPrimitiveType() const noexcept
	{
		return Primitive;
	}

private:
	uint32 Stride;
	ERHIPrimitiveType Primitive;
};

template<class T> class TRHIResourceRef
{
	T* Resource = nullptr;
public:
	TRHIResourceRef() = default;
	explicit TRHIResourceRef(T* In)
	{
		Reset(In);
	}
	~TRHIResourceRef()
	{
		Reset();
	}

	TRHIResourceRef(const TRHIResourceRef&) = delete;
	TRHIResourceRef& operator=(const TRHIResourceRef&) = delete;
	TRHIResourceRef(TRHIResourceRef&& Other) noexcept
		:Resource(Other.Resource)
	{
		Other.Resource = nullptr;
	}
	TRHIResourceRef& operator=(TRHIResourceRef&& Other) noexcept
	{
		if (this != &Other)
		{
			Reset();
			Resource = Other.Resource;
			Other.Resource = nullptr;
		}

		return *this;
	}

	void Reset(T* In = nullptr) noexcept
	{
		if (In)
			In->AddRef();
		T* Old = Resource;
		Resource = In;
		if (Old)
			Old->Release();
	}

	T* Get() const noexcept
	{
		return Resource;
	}

	explicit operator bool() const noexcept
	{
		return Resource != nullptr;
	}
};