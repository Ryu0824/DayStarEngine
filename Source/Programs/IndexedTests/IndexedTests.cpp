#include "../TestSupport/FakeTriangleRHI.h"
#include "SimpleMeshData.h"
#include "Math/Vector.h"
#include <iostream>

#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while(false)
int main()
{
    try
    {
        constexpr auto Mesh = FSimpleMeshData::Cube();
        static_assert(sizeof(Mesh.Vertices) == 24 * 28 && sizeof(Mesh.Indices) == 72);
        for (uint32 I = 0; I < 36; I += 3)
        {
            auto Point = [&](uint32 N) {
                const auto Index = Mesh.Indices[I + N];
                REQUIRE(Index / 4u == I / 6u);
                const auto& P = Mesh.Vertices[Index].Position;
                return FVector(P[0], P[1], P[2]);
            };
            auto A = Point(0), B = Point(1), C = Point(2);
            REQUIRE((B - A).Cross(C - A).Dot(A) > 0);
        }
        FRHIGraphicsPipelineDesc Pipeline{};
        REQUIRE(!Pipeline.DepthStencil.DepthEnable && !Pipeline.DepthStencil.DepthWriteEnable);
        FTestState State;
        FFakeDynamicRHI Backend(State);
        FRHICommandListImmediate List;
        List.BindBackend(Backend);
        State.PipelineBound = true;
        auto Rejected = [&](uint32 First) {
            try { List.DrawIndexedPrimitive(3, First, 0); }
            catch (const std::out_of_range&) { return true; }
            return false;
        };
        REQUIRE(Rejected(0));
        for (auto Format : { ERHIIndexFormat::UInt16, ERHIIndexFormat::UInt32 })
        {
            FRHIIndexBufferDesc Desc{3, Format};
            const uint32 Bytes = 3 * Desc.Stride();
            REQUIRE(!Desc.Valid(Bytes - 1) && Desc.Valid(Bytes));
            const uint32 Data[3]{};
            TRHIResourceRef<FRHIIndexBuffer> Buffer(Backend.RHICreateIndexBuffer(Desc, Data, Bytes));
            REQUIRE(Buffer.Get()->GetFormat() == Format && Buffer.Get()->GetIndexCount() == 3);
            List.SetIndexBuffer(Buffer.Get());
            REQUIRE(Rejected(1) && Rejected(~0u));
            Desc.IndexCount = 0x80000000u;
            REQUIRE(!Desc.Valid(0));
        }
        REQUIRE(!State.LiveResources);
        return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what(); return 1; }
}
