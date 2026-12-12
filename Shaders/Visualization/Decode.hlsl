// Force hardware BC7 decoding, independent of the CPU reference.
Texture2D<float4> bc : register(t0);
RWStructuredBuffer<uint> result : register(u0);
cbuffer Dimensions : register(b0){ uint width; uint height; }
[numthreads(8,8,1)]
void Decode(uint3 p:SV_DispatchThreadID){
    if(p.x>=width || p.y>=height)return;
    uint4 v=uint4(round(saturate(bc.Load(int3(p.xy,0)))*255));
    result[p.y*width+p.x]=v.x|(v.y<<8)|(v.z<<16)|(v.w<<24);
}
