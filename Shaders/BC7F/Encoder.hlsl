// Shader.jp HLSL adaptation of Basis Universal bc7f, Apache-2.0.
// Copyright 2016-2026 Binomial LLC. See ThirdParty/basis_universal/{LICENSE,NOTICE}.
// Changes: vector covariance, shared mode scorer, ranked partial path, generic LS fit and bit writer.
#include "Tables.hlsli"
Texture2D<float4> source : register(t0);
RWStructuredBuffer<uint4> outputBlocks : register(u0);
RWStructuredBuffer<float> estimates : register(u1);
cbuffer Params : register(b0) {
    uint columns, rows, usePartial, testPatterns, collect;
}
#if OPT
static const uint partial=0;
#else
#define partial usePartial
#endif
static float4 px[16];
float max4(float4 x){return max(max(x.x,x.y),max(x.z,x.w));}
float sum4(float4 x){return dot(x,1.0.xxxx);}
float4 rotateChannel(float4 x,uint r){
    if(r==1)return x.wyzx;
    if(r==2)return x.xwzy;
    if(r==3)return x.xywz;
    return x;
}
struct Stats {
    float4 mean,lo,hi,axis,var;
    float4 corr;
    float residual,n;
};
// Unnormalized covariance. Use a high-energy row and two power steps.
Stats moments(uint n,uint p,uint s,uint rot,bool dual){
    Stats a=(Stats)0;
    a.lo=255;
    float4x4 C=(float4x4)0;
    [unroll] for(uint i=0;i<16;i++){
        float4 x=rotateChannel(px[i],rot);
        if(subsetAt(n,p,i)==s){
            a.n++;a.mean+=x;a.lo=min(a.lo,x);a.hi=max(a.hi,x);
            [unroll] for(uint k=0;k<4;k++)C[k]+=x[k]*x;
        }
    }
    a.mean/=max(1,a.n);
    [unroll] for(uint k=0;k<4;k++){
        C[k]-=a.mean[k]*a.mean*a.n;
        a.var[k]=max(C[k][k],0);
    }
    float4 scale=rsqrt(max(1,a.var));
    [unroll] for(uint k=0;k<4;k++)
        a.corr[k]=sum4(abs(C[k]*scale[k]*scale))-min(1,a.var[k]);
    if(dual){
        C[3]=0;C[0].w=C[1].w=C[2].w=0;a.var.w=0;
    }
    float4 v=C[0];float peak=a.var.x;
    [unroll] for(uint k=1;k<4;k++)if(a.var[k]>peak){v=C[k];peak=a.var[k];}
    [unroll] for(uint j=0;j<2;j++)v=mul(C,v/max(max4(abs(v)),1));
    a.axis=dot(v,v)>1e-10?normalize(v):float4(1,0,0,0);
    a.residual=max(0,sum4(a.var)-dot(a.axis,mul(C,a.axis)));
    return a;
}
// analytical_quant_est_sse(): endpoint noise plus selector noise scaled by squared span.
float quant(float levels,float N,float channels,float span2,float discount){
    float blend=(2*N-1)/(3*(N-1));
    float ep=255/(levels-1);
    return ((levels==256?0:ep*ep*blend*channels*discount)+span2/((N-1)*(N-1)))/12;
}
float predict(Stats a,uint m,uint sel){
    float4 span=a.hi-a.lo;
    bool dp=m==4||m==5;
    bool alpha=(m==6||m==7)&&a.lo.a<255;
    float q=quant(1u<<rgbbits[m],1u<<(ibits[m]+sel),alpha?4:3,
        dot(span.rgb,span.rgb)+(alpha?span.a*span.a:0),m==1?.85:(m==0||m==3||m==7?.95:1));
    if(dp)q+=quant(1u<<abits[m],m==4&&sel==0?8:4,1,span.a*span.a,1);
    return a.residual+a.n*q;
}
struct Choice {uint mode,part,rot,sel;float err;};
void offer(inout Choice best,inout Choice next,uint m,uint p,uint rot,uint sel,float e){
    Choice c={m,p,rot,sel,e};
    if(e<best.err){next=best;best=c;}
    else if(e<next.err)next=c;
}
// 2 clusters: distance to a binary template. 3 clusters: minimize mismatch over label permutations.
uint3 partitions(Stats a,bool three){
    uint pos=0,l=0,h=0;
    float threshold=.42*sqrt(max(0,(sum4(a.var)-a.residual)/16));
    [unroll] for(uint i=0;i<16;i++){
        float t=dot(px[i]-a.mean,a.axis);
        pos|=(uint)(t>0)<<i;
        l|=(uint)(t< -threshold)<<(i*2);
        h|=(uint)(t>threshold)<<(i*2);
    }
    uint mid=0x55555555^(l|h);
    uint3 best=0xffffffff;
    [loop] for(uint p=0;p<64;p++){
        uint d=countbits(candidateSectionBit[p]^pos);
        best.x=min(best.x,min(d,16-d)*256+p);
        if(three){
            uint bits=candidateSectionBit2[p];
            uint y=bits&0x55555555,z=(bits>>1)&0x55555555,x=0x55555555^(y|z);
            uint correct=max(max(countbits((x&l)|(y&mid)|(z&h)),countbits((x&l)|(z&mid)|(y&h))),
                max(max(countbits((y&l)|(x&mid)|(z&h)),countbits((y&l)|(z&mid)|(x&h))),
                    max(countbits((z&l)|(x&mid)|(y&h)),countbits((z&l)|(y&mid)|(x&h)))));
            best.z=min(best.z,(16-correct)*256+p);
            if(p<16)best.y=best.z;
        }
    }
    return best&63;
}
void selectModes(out Choice best,out Choice next){
    Stats a=moments(1,0,0,0,false);
    bool alpha=a.lo.a<255;
    best=next=(Choice)0;best.err=next.err=1e30;
    offer(best,next,6,0,0,0,predict(a,6,0));
    float energy=max4(a.var);
    if(energy<(alpha?32:320))return;
    bool three=!alpha&&energy>=8000;
    if(energy>=1600&&a.residual>max(16,.004*sum4(a.var))){
        uint3 pats=partitions(a,three);
        float2 score=0;
        [loop] for(uint s=0;s<2;s++){
            Stats b=moments(2,pats.x,s,0,false);
            score+=float2(predict(b,alpha?7:1,0),predict(b,3,0));
        }
        offer(best,next,alpha?7:1,pats.x,0,0,score.x);
        if(!alpha)offer(best,next,3,pats.x,0,0,score.y);
        if(three){
            float2 e=0;
            [loop] for(uint s=0;s<3;s++){
                Stats b=moments(3,pats.y,s,0,false);
                e.x+=predict(b,0,0);
                if(pats.z!=pats.y)b=moments(3,pats.z,s,0,false);
                e.y+=predict(b,2,0);
            }
            offer(best,next,0,pats.y,0,0,e.x);
            offer(best,next,2,pats.z,0,0,e.y);
        }
    }
    // Separate the least correlated varying component.
    float weak=100;uint r=0;
    [unroll] for(uint k=0;k<4;k++)if(a.var[k]>=16&&a.corr[k]<weak){weak=a.corr[k];r=(k+1)%4;}
    if(weak<(alpha?2.985:1.7)){
        Stats b=moments(1,0,0,r,true);
        offer(best,next,4,0,r,0,predict(b,4,0));
        offer(best,next,4,0,r,1,predict(b,4,1));
        offer(best,next,5,0,r,0,predict(b,5,0));
    }
}
void put(inout uint4 data,inout uint offset,uint value,uint bits){
    if(bits==0)return;
    uint w=offset>>5,sh=offset&31;
    value&=(1u<<bits)-1;
    data[w]|=value<<sh;
    if(sh+bits>32)data[(w+1)&3]|=value>>(32-sh);
    offset+=bits;
}
uint4 expandColor(uint4 q,uint4 bits){
    uint4 hi=q<<(8-bits);
    return hi|(hi>>bits);
}
uint4 rounded(float4 ep,uint4 bits,uint pb,uint parity){
    float4 v=saturate(ep/255)*float4((1u<<bits)-1);
    return (uint4)clamp(floor((v-parity)/(1+pb)+.5),0,float4((1u<<(bits-pb))-1));
}
uint selector(float t,uint bits){return uint(saturate(t)*((1u<<bits)-1)+.5);}
uint weight(uint i,uint bits){return weights[(1u<<bits)-4+i];}
float4 maskColor(bool dual,bool noA){return float4(1,1,1,dual||noA?0:1);}

// Fit endpoints only after the mode decision. Correct the anchor by reversing each affected ramp.
uint4 encodeBlock(Choice c,out float sse){
    uint m=c.mode,n=nsub[m],p=c.part,rb=rgbbits[m],ab=abits[m],pb=hasp[m];
    uint ib=ibits[m],jb=m==4?3:2,cb=c.sel?jb:ib,db=c.sel?ib:jb;
    bool dp=m==4||m==5;
    uint4 bits=uint4(rb,rb,rb,ab?ab:rb)+pb;
    float4 mask=maskColor(dp,!ab);
    uint4 endpoints[6];uint parity[6];
    uint idx[16],idxA[16];
    sse=0;
    [loop] for(uint s=0;s<n;s++){
        Stats a=moments(n,p,s,c.rot,dp);
        float4 axis=a.axis*mask;
        float low=1e10,high=-1e10;
        [unroll] for(uint i=0;i<16;i++)if(subsetAt(n,p,i)==s){
            float t=dot(rotateChannel(px[i],c.rot)-a.mean,axis);
            low=min(low,t);high=max(high,t);
        }
        float4 left=a.mean+low*axis,right=a.mean+high*axis;
        // One least-squares solve with fixed indices.
        float sum=0,sum2=0;float4 sumX=0;
        [unroll] for(uint i=0;i<16;i++)if(subsetAt(n,p,i)==s){
            float4 x=rotateChannel(px[i],c.rot);
            float t=(dot(x-a.mean,axis)-low)/max(high-low,1e-5);
            float w=weight(selector(t,cb),cb)/64.0;
            sum+=w;sum2+=w*w;sumX+=x*w;
        }
        float det=sum2-sum*sum/a.n;
        if(det>1e-5){
            float4 slope=(sumX-a.mean*sum)/det;
            left=a.mean-slope*(sum/a.n);right=left+slope;
        }
        if(dp){left.w=a.lo.w;right.w=a.hi.w;}
        uint4 q0=0,q1=0;uint p0=0,p1=0;
        float best=1e30;
        [loop] for(uint k=0;k<(pb?(m==1?2:4):1);k++){
            uint u=k&1,v=m==1?u:(k>>1);
            if(m==6&&a.lo.w==255&&k!=3)continue;
            uint4 l=rounded(left,bits,pb,u),h=rounded(right,bits,pb,v);
            float4 dl=(float4(expandColor((l<<pb)|u,bits))-left);
            float4 dh=(float4(expandColor((h<<pb)|v,bits))-right);
            float e=dot(dl*dl+dh*dh,float4(1,1,1,ab?1:0));
            if(e<best){best=e;q0=l;q1=h;p0=u;p1=v;}
        }
        float4 lo=expandColor((q0<<pb)|p0,bits),hi=expandColor((q1<<pb)|p1,bits);
        if(!ab)lo.w=hi.w=255;
        float4 dir=(hi-lo)*mask;
        float4 proj=dir/max(1,dot(dir,dir));
        uint fix=anchor(n,p,s);
        float4 f=rotateChannel(px[fix],c.rot)-lo;
        bool flip=dot(f,proj)>=.5;
        bool flipA=dp&&f.w>=.5*max(1,hi.w-lo.w);
        endpoints[s*2]=flip?q1:q0;endpoints[s*2+1]=flip?q0:q1;
        parity[s*2]=flip?p1:p0;parity[s*2+1]=flip?p0:p1;
        if(dp){
            endpoints[s*2].a=flipA?q1.a:q0.a;endpoints[s*2+1].a=flipA?q0.a:q1.a;
        }
        [unroll] for(uint i=0;i<16;i++)if(subsetAt(n,p,i)==s){
            float4 x=rotateChannel(px[i],c.rot);
            uint ci=selector(dot(x-lo,proj),cb);
            uint ai=dp?selector((x.w-lo.w)/max(1,hi.w-lo.w),db):0;
            if(partial){
                float4 w=weight(ci,cb);
                if(dp)w.w=weight(ai,db);
                float4 delta=floor((lo*(64-w)+hi*w+32)/64)-x;
                sse+=dot(delta,delta);
            }
            if(flip)ci=(1u<<cb)-1-ci;
            if(flipA)ai=(1u<<db)-1-ai;
            idx[i]=c.sel?ai:ci;idxA[i]=c.sel?ci:ai;
        }
    }
    uint4 block=1u<<m;block.yzw=0;uint cursor=m+1;
    put(block,cursor,p,pwidth[m]);
    if(dp)put(block,cursor,c.rot,2);
    if(m==4)put(block,cursor,c.sel,1);
    [loop] for(uint k=0;k<(ab?4:3);k++)
        [loop] for(uint j=0;j<n*2;j++)put(block,cursor,endpoints[j][k],k==3?ab:rb);
    if(pb) [loop] for(uint j=0;j<n*2;j+=(m==1?2:1))put(block,cursor,parity[j],1);
    [unroll] for(uint i=0;i<16;i++)
        put(block,cursor,idx[i],ib-(uint)(anchor(n,p,subsetAt(n,p,i))==i));
    if(dp)[unroll] for(uint i=0;i<16;i++)put(block,cursor,idxA[i],jb-(uint)(i==0));
    return block;
}
[numthreads(8,8,1)]
void Encode(uint3 id:SV_DispatchThreadID){
    if(id.x>=columns||id.y>=rows)return;
    uint index=id.y*columns+id.x;
    [unroll] for(uint i=0;i<16;i++)px[i]=round(source.Load(int3(id.xy*4+uint2(i%4,i/4),0))*255);
    Choice a,b;
    if(testPatterns){
        uint m=(index/64)%8;
        a.mode=m;a.part=(index%64)&((1u<<pwidth[m])-1);
        a.rot=(m==4||m==5)?index%4:0;a.sel=m==4?(index/4)%2:0;a.err=0;b=a;
    }else selectModes(a,b);
    float e;uint4 block=encodeBlock(a,e);
    if(partial&&b.err<1e29){
        float other;uint4 trial=encodeBlock(b,other);
        if(other<e){block=trial;a=b;}
    }
    outputBlocks[index]=block;
    if(collect)estimates[index]=a.err;
}
