// Independent DCC parity reconstruction. Offsets describe quarter-source texels.
Texture2D<float4> sourceImage:register(t0);
SamplerState imageSampler:register(s8);
cbuffer Geometry:register(b0){float4 nearStep;float4 farStep;};
float4 readAt(float2 p){return sourceImage.SampleLevel(imageSampler,p,0);}
float4 main(float2 uv:TEXCOORD0,float4 position:SV_POSITION):SV_TARGET {
 uint2 parity=uint2(floor(position.xy))&1;precise float value;
 if(all(parity==0))value=readAt(uv+nearStep.xy).x;
 else if(all(parity==1))value=readAt(uv-nearStep.xy).y;
 else if(parity.x==1){
  float4 a=readAt(uv+float2(-nearStep.x,-nearStep.w));
  float4 b=readAt(uv+float2(-farStep.x,nearStep.y));
  float4 c=readAt(uv+float2(-nearStep.x,nearStep.y));
  float4 d=readAt(uv+nearStep.zy);
  precise float2 sum=a.zw+b.zw;sum+=c.zw;sum+=d.zw;
  precise float gy=sum.y+readAt(uv+float2(-nearStep.x,farStep.y)).w;
  precise float extra=readAt(uv+float2(-farStep.x,-nearStep.w)).z+readAt(uv+float2(nearStep.z,-nearStep.w)).z;
  extra+=readAt(uv+float2(farStep.z,-nearStep.w)).z;extra+=readAt(uv+float2(farStep.z,nearStep.y)).z;
  precise float gx=sum.x+extra;precise float vertical=a.y+c.y;
  if(gx*.71875f<gy)value=vertical*.5f;
  else if(gy*1.84f<gx)value=(c.x+d.x)*.5f;
  else {value=c.x+vertical;value=(value+d.x)*.25f;}
 }else{
  float4 a=readAt(uv+float2(nearStep.x,-farStep.y));
  float4 b=readAt(uv-float2(nearStep.z,nearStep.y));
  float4 c=readAt(uv+float2(nearStep.x,-nearStep.y));
  float4 d=readAt(uv+nearStep.xw);
  precise float2 sum=a.zw+b.zw;sum+=c.zw;sum+=d.zw;
  precise float extra=readAt(uv+float2(-nearStep.z,-farStep.y)).w+readAt(uv+float2(-nearStep.z,nearStep.w)).w;
  extra+=readAt(uv+float2(-nearStep.z,farStep.w)).w;extra+=readAt(uv+float2(nearStep.x,farStep.w)).w;
  precise float gy=sum.y+extra;precise float gx=sum.x+readAt(uv+float2(farStep.x,-nearStep.y)).z;
  precise float horizontal=c.x+d.x;
  if(gx*1.84f<gy)value=horizontal*.5f;
  else if(gy*.71875f<gx)value=(c.y+b.y)*.5f;
  else {value=horizontal+b.y;value=(value+c.y)*.25f;}
 }
 return float4(value,1,1,1);
}
