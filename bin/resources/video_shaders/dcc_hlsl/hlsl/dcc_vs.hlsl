// Independent DCC vertex contract: pass through clip position and texture coordinates.
struct Output {float2 uv:TEXCOORD0;float4 position:SV_POSITION;};
Output main(float4 position:POSITION,float4 color:COLOR,float2 uv:TEXCOORD0){Output o;o.uv=uv;o.position=position;return o;}
