// Independent screen RAISR: tensor/coherence hash, binary pattern override,
// symmetric tap interpolation and local bilinear envelope limiting.
#ifndef FACTOR
#define FACTOR 2
#endif
Texture2D<float> sourceImage:register(t0);
Texture2D<float> filters:register(t1);
RWTexture2D<float> destination:register(u0);
RWTexture2D<float> previous:register(u1);
RWTexture2D<float> nextHistory:register(u2);
cbuffer Geometry:register(b0){int2 sourceOffset;int2 sourceSize;int2 destinationOffset;int2 destinationSize;};
groupshared float tile[20][20];
groupshared float3 tensor[18][18];
groupshared uint changed;
float sampleTile(int2 p){return tile[p.y][p.x];}
int bucket(int2 p){
 precise float3 rows[3];
 [unroll]for(int j=0;j<3;++j){rows[j]=tensor[p.y+j][p.x];rows[j]+=tensor[p.y+j][p.x+1];rows[j]+=tensor[p.y+j][p.x+2];}
 precise float3 sum=(rows[0]+(rows[1]+rows[2]))*(1.f/9.f);
 precise float trace=sum.x+sum.y;
 precise float determinant=mad(sum.x,sum.y,-sum.z*sum.z);
 precise float discriminant=mad(trace*trace,.25f,-determinant);
 precise float eigenvalue=max(mad(trace,.5f,sqrt(max(discriminant,0))),0);
 precise float delta=eigenvalue-sum.x;
 precise float angle=atan2(delta,sum.z+1e-7f);
 precise float high=sqrt(eigenvalue),low=sqrt(max(mad(trace,.5f,-sqrt(max(discriminant,0))),0));
 precise float denominator=low+high;
 precise float coherence=(high-low)/denominator;
 int direction=(int)clamp(round(angle*asfloat(0x40601716)),0,11);
 int hash=direction+(int)min(round(high),1)*12+(denominator<1e-7f?0:(int)saturate(round(coherence+.1f))*24);
 int pattern=0,bit=7;float center=sampleTile(p+2);
 [unroll]for(int y=0;y<3;++y)[unroll]for(int x=0;x<3;++x){if(x==1&&y==1)continue;if(abs(sampleTile(p+1+int2(x,y))-center)>.05f)pattern|=1<<bit;--bit;}
 switch(pattern){case 50:case 76:case 186:case 93:case 178:case 77:case 94:case 122:case 47:case 151:case 233:case 244:case 7:case 41:case 148:case 224:return 49;}
 return hash;
}
[numthreads(4,16,1)]
void main(uint3 group:SV_GroupID,uint3 local:SV_GroupThreadID,uint lane:SV_GroupIndex){
 int2 origin=int2(group.xy)*16;
 if(lane==0)changed=0;
 GroupMemoryBarrierWithGroupSync();
 for(uint k=lane;k<400;k+=64){int2 q=int2(k%20,k/20),p=clamp(origin+q-2,0,sourceSize-1)+sourceOffset;float value=sourceImage.Load(int3(p,0));tile[q.y][q.x]=value;nextHistory[p]=value;if(abs(previous[p]-value)>0)InterlockedOr(changed,1);}
 GroupMemoryBarrierWithGroupSync();
 if(changed==0)return;
 for(uint k=lane;k<324;k+=64){int2 p=int2(k%18,k/18);precise float dx=sampleTile(p)-sampleTile(p+int2(2,0));dx=mad(sampleTile(p+int2(0,1))-sampleTile(p+int2(2,1)),5,dx);dx+=sampleTile(p+int2(0,2))-sampleTile(p+2);dx*=1.f/7.f;precise float dy=sampleTile(p)-sampleTile(p+int2(0,2));dy=mad(sampleTile(p+int2(1,0))-sampleTile(p+int2(1,2)),5,dy);dy+=sampleTile(p+int2(2,0))-sampleTile(p+2);dy*=1.f/7.f;tensor[p.y][p.x]=float3(dx*dx,dy*dy,dx*dy);}
 GroupMemoryBarrierWithGroupSync();
 [unroll]for(int pixelIndex=0;pixelIndex<4;++pixelIndex){int2 p=int2(local.x*4+pixelIndex,local.y),global=origin+p;int hash=bucket(p);
  [unroll]for(int oy=0;oy<FACTOR;++oy)[unroll]for(int ox=0;ox<FACTOR;++ox){precise float value=0;
#if FACTOR==1
   [unroll]for(int y=0;y<5;++y)[unroll]for(int x=0;x<5;++x)value=mad(filters.Load(int3(y*5+x,hash,0)),sampleTile(p+int2(x,y)),value);
#else
   const int outputs=FACTOR*FACTOR;int subpixel=oy*FACTOR+ox;
   [unroll]for(int k=0;k<12;++k){int2 q=int2(k%5,k/5);float a=sampleTile(p+q),b=sampleTile(p+4-q);precise float pair=mad(filters.Load(int3(k*outputs+subpixel,hash,0)),a,filters.Load(int3(k*outputs+outputs-1-subpixel,hash,0))*b);value+=pair;}
   value=mad(filters.Load(int3(12*outputs+subpixel,hash,0)),sampleTile(p+2),value);
#endif
   int2 center=p+2,corner=p+int2(ox+1,oy+1);
   float c=sampleTile(center),up=sampleTile(center+int2(0,oy==0?-1:1)),side=sampleTile(center+int2(ox==0?-1:1,0)),diag=sampleTile(center+int2(ox==0?-1:1,oy==0?-1:1));
   precise float base=c*9;
   if(oy==0){base=mad(up,3,base);base=mad(side,3,base);}else{base=mad(side,3,base);base=mad(up,3,base);}base+=diag;
   float a=sampleTile(corner),b=sampleTile(corner+int2(1,0)),cc=sampleTile(corner+int2(0,1)),dd=sampleTile(corner+1);
   float lo=min(min(b,a),min(cc,dd)),hi=max(max(b,a),max(cc,dd));
   precise float radius=min(mad(base,.0625f,-lo),mad(-base,.0625f,hi));
   precise float lower=mad(base,.0625f,-radius),upper=mad(base,.0625f,radius);
   value=abs(lower-upper)>=1e-7f?min(upper,max(lower,value)):lower;
   int2 chunkOrigin=int2((origin.x+local.x*4+(pixelIndex&~1))*FACTOR,global.y*FACTOR);
   if(all(chunkOrigin<destinationSize))destination[global*FACTOR+int2(ox,oy)+destinationOffset]=value;
  }
 }
}
