#pragma once
#include "Math/Vector4.h"
#include <stdexcept>

struct alignas(16) FMatrix
{
	union
	{
		float M[4][4];
#if PLATFORM_ENABLE_SIMD
		__m128 Rows[4];
#endif
	};

	FORCEINLINE FMatrix operator*(const FMatrix& Other)const
	{
		FMatrix Result;
#if PLATFORM_ENABLE_SIMD
		for (int i = 0;i < 4;++i)
		{
			__m128 xxxx = _mm_shuffle_ps(Rows[i], Rows[i], _MM_SHUFFLE(0, 0, 0, 0));
			__m128 vResult = _mm_mul_ps(xxxx, Other.Rows[0]);

			__m128 yyyy = _mm_shuffle_ps(Rows[i], Rows[i], _MM_SHUFFLE(1, 1, 1, 1));
			vResult = _mm_add_ps(vResult, _mm_mul_ps(yyyy, Other.Rows[1]));

			__m128 zzzz = _mm_shuffle_ps(Rows[i], Rows[i], _MM_SHUFFLE(2, 2, 2, 2));
			vResult = _mm_add_ps(vResult, _mm_mul_ps(zzzz, Other.Rows[2]));

			__m128 wwww = _mm_shuffle_ps(Rows[i], Rows[i], _MM_SHUFFLE(3, 3, 3, 3));
			Result.Rows[i] = _mm_add_ps(vResult, _mm_mul_ps(wwww, Other.Rows[3]));
		}
#else
		for (int x = 0;x < 4;++x)
		{
			for (int y = 0;y < 4;++y)
			{
				Result.M[x][y] = 0.0f;
				for (int i = 0;i < 4;++i)
				{
					Result.M[x][y] += M[x][i] * Other.M[i][y];
				}
			}
		}
#endif
		return Result;
	}

	static FMatrix Identity()
	{
		FMatrix A{};
		for (int I = 0;I < 4;++I)
			A.M[I][I] = 1;
		return A;
	}

	static FMatrix MakeTranslation(const FVector& V)
	{
		FMatrix A = Identity();
		A.M[3][0] = V.X;
		A.M[3][1] = V.Y;
		A.M[3][2] = V.Z;
		return A;
	}

	static FMatrix MakeScale(const FVector& V)
	{
		FMatrix A = Identity();
		A.M[0][0] = V.X;
		A.M[1][1] = V.Y;
		A.M[2][2] = V.Z;
		return A;
	}

	static FMatrix MakeRotationX(float Angle)
	{
		const float C = FMath::Cos(Angle);
		const float S = FMath::Sin(Angle);
		FMatrix A = Identity();
		
		A.M[1][1] = C;
		A.M[1][2] = S;
		A.M[2][1] = -S;
		A.M[2][2] = C;
		return A;
	}

	static FMatrix MakeRotationY(float Angle)
	{
		const float C = FMath::Cos(Angle);
		const float S = FMath::Sin(Angle);
		FMatrix A = Identity();

		A.M[0][0] = C;
		A.M[0][2] = -S;
		A.M[2][0] = S;
		A.M[2][2] = C;
		return A;
	}

	static FMatrix MakeRotationZ(float Angle)
	{
		const float C = FMath::Cos(Angle);
		const float S = FMath::Sin(Angle);
		FMatrix A = Identity();

		A.M[0][0] = C;
		A.M[0][1] = S;
		A.M[1][0] = -S;
		A.M[1][1] = C;
		return A;
	}

	static FMatrix MakeLookAt(const FVector& Eye, const FVector& Target, const FVector& Up)
	{
		const FVector F = (Target - Eye).GetSafeNormal();
		const FVector R = Up.Cross(F).GetSafeNormal();

		if (R.SizeSquared() < 0.5f)
			throw std::invalid_argument("Degenerate camera basis");

		const FVector Axes[] = { R,F.Cross(R),F };
		FMatrix A = Identity();

		for (int I = 0;I < 3;++I)
		{
			const auto& V = Axes[I];
			A.M[0][I] = V.X;
			A.M[1][I] = V.Y;
			A.M[2][I] = V.Z;
			A.M[3][I] = -Eye.Dot(V);
		}
		return A;
	}

	static FMatrix MakePerspective(float Fov, float Aspect, float Near, float Far)
	{
		if (!(Fov > 0 && Fov < FMath::Pi && Aspect>0 && Near > 0 && Far > Near)
			|| !std::isfinite(Aspect) || !std::isfinite(Far))
			throw std::invalid_argument("Invalid perspective frustum");

		FMatrix A{};
		A.M[1][1] = 1.0f / FMath::Tan(Fov * 0.5f);
		A.M[0][0] = A.M[1][1] / Aspect;
		A.M[2][2] = Far / (Far - Near);
		A.M[2][3] = 1;
		A.M[3][2] = -Near * A.M[2][2];

		if (!std::isfinite(A.M[0][0]) || !std::isfinite(A.M[3][2]))
			throw std::invalid_argument("Perspective overflow");

		return A;
	}

	FVector4 Transform(const FVector4& V) const
	{
		auto Column = [&](int I)
			{
				return V.X * M[0][I] + V.Y * M[1][I] + V.Z * M[2][I] + V.W * M[3][I];
			};

		return { Column(0),Column(1),Column(2),Column(3) };
	}
};
static_assert(sizeof(FMatrix) == 64 && alignof(FMatrix) == 16);