// Independent DCC diagonal interpolation stage. Preserve ordered gradient sums.
Texture2D<float4> sourceImage:register(t0);
Texture2D<float4> gradient:register(t1);
SamplerState imageSampler:register(s8);
cbuffer Geometry:register(b0){float4 stepSize;};
float4 main(float2 uv:TEXCOORD0,float4 position:SV_POSITION):SV_TARGET {
 precise float2 total=gradient.Sample(imageSampler,uv-stepSize.xy).xz;
 total+=gradient.Sample(imageSampler,uv+float2(0,-stepSize.y)).xz;
 total+=gradient.Sample(imageSampler,uv+float2(stepSize.x,-stepSize.y)).xz;
 total+=gradient.Sample(imageSampler,uv+float2(-stepSize.x,0)).xz;
 float4 middle=gradient.Sample(imageSampler,uv);
 total+=middle.xz;
 total+=gradient.Sample(imageSampler,uv+float2(stepSize.x,0)).xz;
 total+=gradient.Sample(imageSampler,uv+float2(-stepSize.x,stepSize.y)).xz;
 total+=gradient.Sample(imageSampler,uv+float2(0,stepSize.y)).xz;
 total+=gradient.Sample(imageSampler,uv+stepSize.xy).xz;
 precise float center=sourceImage.Sample(imageSampler,uv).x;
 precise float diagonal=center+sourceImage.Sample(imageSampler,uv+stepSize.xy).x;
 precise float value;
 if(total.x>total.y*1.15f){value=diagonal*9-sourceImage.Sample(imageSampler,uv-stepSize.xy).x;value=(value-sourceImage.Sample(imageSampler,uv+stepSize.zw).x)*0.0625f;}
 else{precise float crossValue=sourceImage.Sample(imageSampler,uv+float2(stepSize.x,0)).x+sourceImage.Sample(imageSampler,uv+float2(0,stepSize.y)).x;
  if(total.y>total.x*1.15f){value=crossValue*9-sourceImage.Sample(imageSampler,uv+float2(stepSize.z,-stepSize.y)).x;value=(value-sourceImage.Sample(imageSampler,uv+float2(-stepSize.x,stepSize.w)).x)*0.0625f;}
  else value=(diagonal+crossValue)*.25f;
 }
 return float4(center,value,middle.y,middle.w);
}
