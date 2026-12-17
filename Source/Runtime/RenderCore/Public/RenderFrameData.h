#pragma once
#include "Math/Matrix.h"
#include "Timing/FrameTime.h"
#include "RHIPresentation.h"
#include <type_traits>

struct alignas(16) FTransformUniforms
{
	FMatrix WorldViewProjection;
};

static_assert(sizeof(FTransformUniforms) == 64 && std::is_trivially_copyable_v<FTransformUniforms>);

struct FRenderFrameData
{
	FRHIPresentFrame Output;
	FTransformUniforms Transform;
	uint64 Revision = 0;
};

class FSceneView
{
	FMatrix View = FMatrix::MakeLookAt({ 0,0,-200 }, { 0,0,0 }, { 0,1,0 });
	FMatrix Projection{};
	FMatrix World{};
	FMatrix ViewProjection{};

	float VerticalFov = FMath::DegreeToRadians(60);
	double LastTime = -1;
	FRenderFrameData Cached{};
	bool ViewDirty = true;
	bool ProjectionDirty = true;

public:
	void SetCamera(const FVector& Eye, const FVector& Target, const FVector& Up)
	{
		View = FMatrix::MakeLookAt(Eye, Target, Up);
		ViewDirty = true;
	}

	void SetVerticalFov(float Radians)
	{
		if (!(Radians > 0 && Radians < FMath::Pi))
			throw std::invalid_argument("Invalid FOV");

		if (VerticalFov != Radians)
		{
			VerticalFov = Radians;
			ProjectionDirty = true;
		}
	}

	FRenderFrameData Build(uint32 Width, uint32 Height, const FFrameTime& Time)
	{
		if (!Width || !Height || !std::isfinite(Time.TotalSeconds) || Time.TotalSeconds < 0)
			throw std::invalid_argument("Invalid frame inputs");

		if (ProjectionDirty || Width != Cached.Output.Width || Height != Cached.Output.Height)
		{
			Projection = FMatrix::MakePerspective(VerticalFov, float(Width) / float(Height), 10, 100000);
			Cached.Output.Width = Width;
			Cached.Output.Height = Height;
			ViewDirty = true;
			ProjectionDirty = false;
		}

		if (ViewDirty)
			ViewProjection = View * Projection;

		if (ViewDirty || LastTime != Time.TotalSeconds)
		{
			if (LastTime != Time.TotalSeconds)
			{
				LastTime = Time.TotalSeconds;
				const float Angle = float(std::fmod(LastTime, 8.0)) * FMath::Pi / 4;
				World = FMatrix::MakeScale({ 100,100,100 }) * FMatrix::MakeRotationX(Angle * 2) * FMatrix::MakeRotationZ(Angle);
			}
			Cached.Transform.WorldViewProjection = World * ViewProjection;
			++Cached.Revision;
			ViewDirty = false;
		}

		return Cached;
	}
};

using FTriangleView = FSceneView;