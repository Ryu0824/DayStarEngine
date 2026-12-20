#pragma once
#include "CoreTypes.h"

struct FMeshVertex
{
	float Position[3];
	float Color[4];
};
static_assert(sizeof(FMeshVertex) == 28);

struct FSimpleMeshData
{
	FMeshVertex Vertices[24]{};
	uint16 Indices[36]{};

	static constexpr FSimpleMeshData Cube() noexcept
	{
		FSimpleMeshData Mesh{};

		constexpr uint16 Faces[6][4] =
		{
			{ 0,4,6,2 },{ 1,3,7,5 },{ 0,1,5,4 },
			{ 2,6,7,3 },{ 0,2,3,1 },{ 4,5,7,6 }
		};

		constexpr float Colors[6][3] =
		{
			{ 0.12f,0.65f,1 },{ 1,0.35f,0.14f },{ 0.15f,0.88f,0.67f },
			{ 0.6f,0.34f,1 },{ 1,0.21f,0.5f },{ 1,0.8f,0.25f }
		};

		constexpr uint16 Order[] = { 0,1,2,0,2,3 };

		for (uint32 Face = 0;Face < 6;++Face)
		{
			for (uint32 N = 0;N < 4;++N)
			{
				auto& V = Mesh.Vertices[Face * 4 + N];
				for (uint32 Axis = 0;Axis < 3;++Axis)
				{
					V.Position[Axis] = (Faces[Face][N] & (1u << Axis)) ? 0.5f : -0.5f;
					V.Color[Axis] = Colors[Face][Axis];
				}
				V.Color[3] = 1;
			}

			for (uint32 N = 0;N < 6;++N)
				Mesh.Indices[Face * 6 + N] = static_cast<uint16>(Face * 4 + Order[N]);
		}
		return Mesh;
	}
};