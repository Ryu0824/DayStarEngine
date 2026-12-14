#pragma once
#include "Math/Vector.h"

struct alignas(16) FVector4
{
	float X, Y, Z, W;
	static FVector4 Point(const FVector& V)
	{
		return { V.X,V.Y,V.Z,1 };
	}

	static FVector4 Direction(const FVector& V)
	{
		return { V.X,V.Y,V.Z,0 };
	}
};