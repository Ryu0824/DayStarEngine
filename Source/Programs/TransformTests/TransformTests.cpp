#include "RenderFrameData.h"
#include <iostream>
#include <chrono>
#define REQUIRE(X) do { if (!(X)) throw std::runtime_error(#X); } while(false)
bool Close(float A, float B) { return std::abs(A - B) < 0.0001f; }
template<class F> void Invalid(F Fn)
{
    try { Fn(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected invalid input");
}
int main()
{
    try
    {
        const FVector X(1, 0, 0), Y(0, 1, 0), Z(0, 0, 1);
        REQUIRE(X.Cross(Y).Z == 1 && FVector().GetSafeNormal().SizeSquared() == 0);
        REQUIRE(Close(FVector(3, 4, 0).GetSafeNormal().Size(), 1));
        auto A = FMatrix::MakeTranslation({ 3,4,5 }), B = FMatrix::MakeScale({ 2,3,4 });
        REQUIRE(A.Transform(FVector4::Direction(X)).X == 1);
        REQUIRE((A * B).Transform(FVector4::Point(X)).X == 8);
        REQUIRE((B * A).Transform(FVector4::Point(X)).X == 5);
        REQUIRE(Close(FMatrix::MakeRotationZ(FMath::Pi / 2).Transform(FVector4::Point(X)).Y, 1));
        REQUIRE(Close(FMatrix::MakeRotationX(FMath::Pi / 2).Transform(FVector4::Point(Y)).Z, 1));
        REQUIRE(Close(FMatrix::MakeRotationY(FMath::Pi / 2).Transform(FVector4::Point(Z)).X, 1));
        auto V = FMatrix::MakeLookAt({ -200,0,0 }, {}, Z);
        auto P = FMatrix::MakePerspective(FMath::Pi / 3, 2, 10, 100000);
        auto Focus = V.Transform(FVector4::Point({ 0,7,9 }));
        REQUIRE(Focus.X == 7 && Focus.Y == 9 && Focus.Z == 200);
        auto N = P.Transform({ 0,0,10,1 }), F = P.Transform({ 0,0,100000,1 });
        REQUIRE(Close(N.Z / N.W, 0) && Close(F.Z / F.W, 1));
        REQUIRE(Close(P.M[0][0] * 2, P.M[1][1]));
        Invalid([&] {FMatrix::MakeLookAt(X, X, Z);});
        Invalid([&] {FMatrix::MakeLookAt({}, X, X);});
        Invalid([] {FMatrix::MakePerspective(1, 0, 1, 10);});
        Invalid([] {FMatrix::MakePerspective(1, 1, 10, 10);});
        auto Product = V * P;
        for (int I = 0;I < 4;++I) for (int J = 0;J < 4;++J)
        {
            float Ref = 0;
            for (int K = 0;K < 4;++K) Ref += V.M[I][K] * P.M[K][J];
            REQUIRE(Close(Product.M[I][J], Ref));
        }
        FFrameClock Clock;
        using namespace std::chrono;
        steady_clock::time_point T{};
        REQUIRE(Clock.Advance(T).DeltaSeconds == 0);
        REQUIRE(Clock.Advance(T + seconds(2)).DeltaSeconds == 0.1);
        Clock.Pause();
        auto Time = Clock.Advance(T + seconds(9));
        REQUIRE(Time.DeltaSeconds == 0 && Time.FrameNumber == 3 && Time.TotalSeconds == 0.1);
        FTriangleView View;
        auto First = View.Build(800, 600, {}), Same = View.Build(800, 600, {});
        auto Wide = View.Build(1600, 600, {});
        REQUIRE(First.Revision == Same.Revision && First.Revision != Wide.Revision);
        REQUIRE(Close(First.Transform.WorldViewProjection.M[1][0], 2 * Wide.Transform.WorldViewProjection.M[1][0]));
        View.SetCamera({ -300,0,0 }, {}, Z);
        REQUIRE(View.Build(1600, 600, {}).Transform.WorldViewProjection.M[3][3] == 300);
        REQUIRE(First.Transform.WorldViewProjection.M[3][3] == 200);
        return 0;
    }
    catch (const std::exception& E) { std::cerr << E.what(); return 1; }
}
