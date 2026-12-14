struct FVertexInput
{
    float3 Position : POSITION;
    float4 Color : COLOR;
};

struct FVertexOutput
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR;
};

FVertexOutput VSMain(FVertexInput Input)
{
    FVertexOutput Output;
    Output.Position = float4(Input.Position, 1.0f);
    Output.Color = Input.Color;
    return Output;
}

float4 PSMain(FVertexOutput Input) : SV_TARGET
{
    return Input.Color;
}