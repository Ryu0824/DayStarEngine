#pragma once
#include "CoreTypes.h"
#include <cmath>

#ifndef PLATFORM_ENABLE_SIMD 
#if defined(_M_X64) || defined(__SSE2__)
#define PLATFORM_ENABLE_SIMD 1
#else
#define PLATFORM_ENABLE_SIMD 0
#endif
#endif

#if PLATFORM_ENABLE_SIMD
	#include <xmmintrin.h>
	#include <smmintrin.h>
#endif

#if defined(_MSC_VER)
#define FORCEINLINE __forceinline
#else
#define FORCEINLINE inline __attribute__((always_inline))
#endif

struct FMath
{
	static constexpr float Pi = 3.14159265358979323846f;
	static constexpr float DegreeToRadians(float Degrees) { return Degrees * (Pi / 180.0f); }
	static FORCEINLINE float Sin(float Value) { return std::sin(Value); }
	static FORCEINLINE float Cos(float Value) { return std::cos(Value); }
	static FORCEINLINE float Tan(float Value) { return std::tan(Value); }

	template<class T>
	static FORCEINLINE T Clamp(const T X, const T Min, const T Max)
	{
		return X < Min ? Min : X < Max ? X : Max;
	}
};