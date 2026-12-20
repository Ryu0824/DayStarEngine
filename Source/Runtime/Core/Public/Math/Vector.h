#pragma once
#include "Math/UnrealMathUtility.h"

struct alignas(16) FVector
{
	union
	{
		struct { float X, Y, Z, W; };
		float V[4];

#if PLATFORM_ENABLE_SIMD
		__m128 Vector;
#endif
	};

	FORCEINLINE FVector() :X(0.f), Y(0.f), Z(0.f), W(0.f) {};
	FORCEINLINE FVector(float InX, float InY, float InZ) :X(InX), Y(InY), Z(InZ), W(0.f) {};
#if PLATFORM_ENABLE_SIMD
	FORCEINLINE FVector(__m128 InVector) :Vector(InVector) {}
#endif

	FORCEINLINE FVector operator+(const FVector& Other) const
	{
#if PLATFORM_ENABLE_SIMD
		return FVector(_mm_add_ps(Vector, Other.Vector));
#else
		return FVector(X + Other.X, Y + Other.Y, Z + Other.Z);
#endif
	}

	FORCEINLINE float Dot(const FVector& Other) const
	{
#if PLATFORM_ENABLE_SIMD
		const __m128 Products = _mm_mul_ps(Vector, Other.Vector);
		alignas(16) float Values[4];
		_mm_store_ps(Values, Products);
		return Values[0] + Values[1] + Values[2];
#else
		return (X * Other.X) + (Y * Other.Y) + (Z * Other.Z);
#endif
	}

	FVector operator-(const FVector& B) const
	{
		return { X - B.X,Y - B.Y,Z - B.Z };
	}

	FVector operator*(float S) const
	{
		return { X * S,Y * S,Z * S };
	}

	float SizeSquared() const
	{
		return Dot(*this);
	}

	float Size() const
	{
		return std::sqrt(SizeSquared());
	}

	FVector Cross(const FVector& B) const
	{
		return { Y * B.Z - Z * B.Y,Z * B.X - X * B.Z,X * B.Y - Y * B.X };
	}

	FVector GetSafeNormal(float Tolerance = 1.e-6f) const
	{
		const float N = SizeSquared();
		if (!std::isfinite(N) || !(N > Tolerance * Tolerance))
			return {};

		return (*this) * (1.0f / std::sqrt(N));
	}
};