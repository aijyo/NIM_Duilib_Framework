// Independent DCC gradient stage. cb0.zw are one source texel.
Texture2D<float4> sourceImage:register(t0);
SamplerState imageSampler:register(s8);
cbuffer Geometry:register(b0){float4 geometry;};
float4 main(float2 uv:TEXCOORD0,float4 position:SV_POSITION):SV_TARGET {
 precise float center=sourceImage.Sample(imageSampler,uv).x;
 precise float diagonal=sourceImage.Sample(imageSampler,uv+geometry.zw).x;
 precise float down=sourceImage.Sample(imageSampler,uv+float2(0,geometry.w)).x;
 precise float right=sourceImage.Sample(imageSampler,uv+float2(geometry.z,0)).x;
 return abs(float4(right-down,center-down,center-diagonal,center-right));
}
