// Independent edge-directed DCC compute reconstruction. Source-domain gradients
// use the original 100/115 comparisons and 40-unit stabilizing bias.
Texture2D<float4> sourceImage : register(t0);
RWTexture2D<float> outputImage : register(u0);
cbuffer Geometry : register(b0) { int4 lastPixel; };
groupshared float sourceTile[20][20];
groupshared float diagonalTile[17][17];
groupshared int2 tileOrigin;
float pixel(int2 p) { int2 q=p-tileOrigin+2;return sourceTile[q.y][q.x]; }
float diagonal(int2 p) {
 precise float3 crossGradient=0,forwardGradient=0;
 [unroll] for(int x=0;x<3;++x) {
  precise float a=abs(pixel(p+int2(x, -1))-pixel(p+int2(x-1,0)));
  a+=abs(pixel(p+int2(x,0))-pixel(p+int2(x-1,1)));
  a+=abs(pixel(p+int2(x,1))-pixel(p+int2(x-1,2)));
  crossGradient[x]=a;
  precise float b=abs(pixel(p+int2(x-1,-1))-pixel(p+int2(x,0)));
  b+=abs(pixel(p+int2(x-1,0))-pixel(p+int2(x,1)));
  b+=abs(pixel(p+int2(x-1,1))-pixel(p+int2(x,2)));
  forwardGradient[x]=b;
 }
 precise float crossSum=dot(crossGradient,float3(1,1,1));
 precise float forwardSum=dot(forwardGradient,float3(1,1,1));
 if(crossSum*100>forwardSum*115)
  return max(dot(float4(pixel(p-1),pixel(p+2),pixel(p+1),pixel(p)),float4(-1,-1,9,9)),0)*.0625;
 if(forwardSum*100>crossSum*115)
  return max(dot(float4(pixel(p+int2(2,-1)),pixel(p+int2(-1,2)),pixel(p+int2(0,1)),pixel(p+int2(1,0))),float4(-1,-1,9,9)),0)*.0625;
 return dot(float4(pixel(p),pixel(p+int2(1,0)),pixel(p+int2(0,1)),pixel(p+1)),float4(1,1,1,1))*.25;
}
float verticalDifference(int2 p) { return abs(pixel(p)-pixel(p+int2(0,1))); }
float horizontalDifference(int2 p) { return abs(pixel(p)-pixel(p+int2(1,0))); }
float cachedDiagonal(int2 p) { int2 q=p-tileOrigin+1;return diagonalTile[q.y][q.x]; }
float horizontal(int2 p) {
 precise float4 v;
 [unroll] for(int x=0;x<4;++x) v[x]=verticalDifference(p+int2(x-1,-1))+verticalDifference(p+int2(x-1,0));
 precise float vs=dot(v,float4(1,1,1,1));
 precise float hs=dot(float3(horizontalDifference(p+int2(-1,0)),horizontalDifference(p),horizontalDifference(p+int2(1,0))),float3(1,1,1));
 hs+=horizontalDifference(p+int2(0,-1));hs+=horizontalDifference(p+int2(0,1));
 precise float a=cachedDiagonal(p+int2(0,-1))+cachedDiagonal(p);
 precise float b=pixel(p)+pixel(p+int2(1,0));
 precise float vg=vs*5+40,hg=hs*8+40;
 if(vg*100>hg*115)return b*.5;
 if(hg*100>vg*115)return a*.5;
 return (a+b)*.25;
}
float vertical(int2 p) {
 precise float vs=dot(float3(verticalDifference(p+int2(-1,0)),verticalDifference(p),verticalDifference(p+int2(1,0))),float3(1,1,1));
 vs+=verticalDifference(p+int2(0,-1));vs+=verticalDifference(p+int2(0,1));
 precise float2 h;
 [unroll] for(int x=0;x<2;++x) {
  h[x]=horizontalDifference(p+int2(x-1,-1))+horizontalDifference(p+int2(x-1,0));
  h[x]+=horizontalDifference(p+int2(x-1,1));h[x]+=horizontalDifference(p+int2(x-1,2));
 }
 precise float hs=dot(h,float2(1,1));
 precise float a=cachedDiagonal(p+int2(-1,0))+cachedDiagonal(p);
 precise float b=pixel(p)+pixel(p+int2(0,1));
 precise float vg=vs*8+40,hg=hs*5+40;
 if(vg*100>hg*115)return a*.5;
 if(hg*100>vg*115)return b*.5;
 return (b+a)*.25;
}
[numthreads(16,4,1)]
void main(uint3 id:SV_DispatchThreadID,uint3 group:SV_GroupID,uint lane:SV_GroupIndex) {
 if(lane==0)tileOrigin=int2(group.xy)*16;
 GroupMemoryBarrierWithGroupSync();
 for(uint k=lane;k<400;k+=64){int2 q=int2(k%20,k/20);sourceTile[q.y][q.x]=sourceImage.Load(int3(clamp(tileOrigin+q-2,0,lastPixel.xy),0)).x;}
 GroupMemoryBarrierWithGroupSync();
 for(uint k=lane;k<289;k+=64){int2 q=int2(k%17,k/17);diagonalTile[q.y][q.x]=diagonal(tileOrigin+q-1);}
 GroupMemoryBarrierWithGroupSync();
 [unroll] for(int i=0;i<4;++i){int2 p=int2(id.x,id.y*4+i);
  if(any(p>lastPixel.xy))continue;
  outputImage[p*2]=pixel(p);
  outputImage[p*2+1]=cachedDiagonal(p);
  outputImage[p*2+int2(1,0)]=horizontal(p);
  outputImage[p*2+int2(0,1)]=vertical(p);
 }
}
