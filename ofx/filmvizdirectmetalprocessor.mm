// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2025 - present Mikael Sundell
// https://github.com/mikaelsundell/filmviz

#include <atomic>
#include "inputtransform.h"
#include "ocioconfig.h"
#include "outputtransform.h"
#include <cstdlib>
#include <exception>

#include "filmvizdirectmetalprocessor.h"
#include "filmvizofxlog.h"

#include "filmvizdirectparams.h"
#include "filmvizsplitcache.h"

#include "filmdirectdata.h"
#include "filmpipeline.h"
#include "granularitymodel.h"
#include "lensmodel.h"
#include "negativeprofile.h"
#include "printprofile.h"
#include "runtimeprofiles.h"
#include "spatialresponsemodel.h"

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <unordered_map>

namespace {

static const char* kDirectMetalSource = R"METAL(
#include <metal_stdlib>
using namespace metal;

#ifndef FILMVIZ_OCIO_INPUT
inline float4 filmviz_ocio_input(float4 value) { return value; }
#endif
#ifdef __METAL_VERSION__
constant uint filmviz_grain_mask [[function_constant(0)]];
constant uint filmviz_negative_route [[function_constant(1)]];
constant uint filmviz_print_route [[function_constant(2)]];
constant bool filmviz_prepared_exposure [[function_constant(3)]];
#define FILMVIZ_PREPARED(p) filmviz_prepared_exposure
#define FILMVIZ_GRAIN(p) (filmviz_grain_mask!=0u)
#define FILMVIZ_NEGATIVE_GRAIN(p) ((filmviz_grain_mask&1u)!=0u)
#define FILMVIZ_PRINT_GRAIN(p) ((filmviz_grain_mask&2u)!=0u)
#define FILMVIZ_NEGATIVE_ROUTE(p) filmviz_negative_route
#define FILMVIZ_PRINT_ROUTE(p) filmviz_print_route
#elif defined(FILMVIZ_VARIANT_GRAIN)
// OpenCL variants: the host compiles the same switches as Metal's function constants.
#define FILMVIZ_GRAIN(p) (FILMVIZ_VARIANT_GRAIN!=0u)
#define FILMVIZ_NEGATIVE_GRAIN(p) ((FILMVIZ_VARIANT_GRAIN&1u)!=0u)
#define FILMVIZ_PRINT_GRAIN(p) ((FILMVIZ_VARIANT_GRAIN&2u)!=0u)
#define FILMVIZ_PREPARED(p) (FILMVIZ_VARIANT_PREPARED!=0u)
#define FILMVIZ_NEGATIVE_ROUTE(p) FILMVIZ_VARIANT_NEGATIVE_ROUTE
#define FILMVIZ_PRINT_ROUTE(p) FILMVIZ_VARIANT_PRINT_ROUTE
#else
#define FILMVIZ_GRAIN(p) (p.grain_enabled!=0u&&(p.negative_grain>0.0f||p.print_grain>0.0f))
#define FILMVIZ_NEGATIVE_GRAIN(p) (p.grain_enabled!=0u&&p.negative_grain>0.0f)
#define FILMVIZ_PRINT_GRAIN(p) (p.grain_enabled!=0u&&p.print_grain>0.0f)
#define FILMVIZ_PREPARED(p) (p.reserved_header0!=0u)
#define FILMVIZ_NEGATIVE_ROUTE(p) p.reserved_header1
#define FILMVIZ_PRINT_ROUTE(p) p.reserved_header2
#endif

struct DirectParams
{
    uint spectral_count;
    uint rgb2spec_resolution;
    uint rgb2spec_forward_count;
    uint input_profile;
    uint output_profile;
    uint reserved_header0;
    uint reserved_header1;
    uint reserved_header2;
    int source_x1; int source_y1; int source_x2; int source_y2;
    int destination_x1; int destination_y1; int destination_x2; int destination_y2;
    int render_x1; int render_y1; int render_x2; int render_y2;
    uint source_row_bytes; uint destination_row_bytes; uint print_coordinate_count; uint reserved1;
    float exposure_stops; float negative_flash_percent; float print_flash_percent; float push_pull_stops;
    float color_density; float color_depth; float negative_bleach_bypass; float print_bleach_bypass;
    float printer_light_red; float printer_light_green; float printer_light_blue; float printer_light_master;
    float middle_gray; float printer_temperature; float wavelength_min_nm; float wavelength_step_nm;
    uint granularity_count; uint frame_seed; uint grain_enabled; uint reserved_grain;
    float negative_grain; float print_grain; float grain_size; float grain_chroma;
    uint grain_tonal_enabled; float grain_shadows; float grain_midtones; float grain_highlights;
    float granularity_density_min; float granularity_density_max;
    float grain_reference_aperture_pixels; float negative_zero_stop_log_exposure;
    float response_response_amount;
    float response_chroma_compression;
    float response_chroma_knee;
    float response_density_center;
    float response_density_width;
    float response_warm_protection;
    float response_warm_hue_center;
    float response_warm_hue_width;
    float response_warm_hue_shift;
    float reserved_response[3];
    float4 reference_negative_exposure;
    float4 reference_negative_density;
    float4 minimum_negative_coordinate;
    float4 neutral_negative_increment;
    float4 calibration_zero_target;
    float4 calibration_zero_measured;
    float4 calibration_minimum_status_m;
    float4 print_target_log_exposure;
    float4 calibration_jacobian_0;
    float4 calibration_jacobian_1;
    float4 calibration_jacobian_2;
    uint4 curve_negative_01;
    uint4 curve_negative_2_print_0;
    uint4 curve_print_12;
};

struct SpatialParams
{
    uint width; uint height; uint radius; uint horizontal;
    uint gamma24; uint reserved0; uint reserved1; uint reserved2;
    float strength; float threshold; float2 reserved_float;
    float4 scatter;
};

inline float4 read_pixel(device const uchar* bytes, uint row_bytes, int x, int y, int x1, int y1)
{
    device const float4* row = reinterpret_cast<device const float4*>(bytes + uint(y-y1)*row_bytes);
    return row[x-x1];
}

inline void write_pixel(device uchar* bytes, uint row_bytes, int x, int y, int x1, int y1, float4 value)
{
    device float4* row = reinterpret_cast<device float4*>(bytes + uint(y-y1)*row_bytes);
    row[x-x1] = value;
}

inline uint find_interval(device const float* scale, uint size, float value)
{
    uint left=0, count=size-2;
    while (count>0) {
        uint step=count>>1, middle=left+step+1;
        if (scale[middle]<=value) { left=middle; count-=step+1; }
        else count=step;
    }
    return min(left,size-2);
}

inline float3 rgb2spec_fetch(device const float* scale, device const float* data, uint res, float3 input)
{
    float3 rgb=clamp(input,0.0f,1.0f);
    if (rgb.x==rgb.y && rgb.y==rgb.z) {
        float v=rgb.x;
        float r=v<=0.0f?-8192.0f:(v>=1.0f?8192.0f:(v-0.5f)/sqrt(v*(1.0f-v)));
        return float3(0.0f,0.0f,r);
    }
    uint dominant=0;
    if (rgb.y>=rgb[dominant]) dominant=1;
    if (rgb.z>=rgb[dominant]) dominant=2;
    float z=rgb[dominant];
    if (z<=0.0f) return float3(data[0],data[1],data[2]);
    float grid=float(res-1)/z;
    float x=rgb[(dominant+1)%3]*grid, y=rgb[(dominant+2)%3]*grid;
    uint xi=min(uint(x),res-2), yi=min(uint(y),res-2), zi=find_interval(scale,res,z);
    uint offset=(((dominant*res+zi)*res+yi)*res+xi)*3;
    uint dx=3, dy=3*res, dz=3*res*res;
    float x1=x-float(xi), y1=y-float(yi);
    float z1=(z-scale[zi])/(scale[zi+1]-scale[zi]);
    float3 result;
    for (uint j=0;j<3;++j) {
        result[j]=((data[offset]* (1-x1)+data[offset+dx]*x1)*(1-y1)+(data[offset+dy]*(1-x1)+data[offset+dy+dx]*x1)*y1)*(1-z1)
            +((data[offset+dz]*(1-x1)+data[offset+dz+dx]*x1)*(1-y1)+(data[offset+dz+dy]*(1-x1)+data[offset+dz+dy+dx]*x1)*y1)*z1;
        ++offset;
    }
    return result;
}

// Preserve spectral shape across scene exposure, including the near-black
// domain. AP0 may have nonpositive Y after gamut conversion/noise; in that
// case use its positive peak, matching FilmPipeline's reconstruction contract.
inline float rgb2spec_scene_scale(float3 ap0,float luminance)
{
    float peak=max(0.0f,max(ap0.x,max(ap0.y,ap0.z)));
    float scale=isfinite(luminance)&&luminance>0.0f?luminance/0.18f:peak;
    return isfinite(scale)&&scale>0.0f?scale:(isfinite(peak)&&peak>0.0f?peak:1.0f);
}

inline float spectrum(float3 coeff, float wavelength)
{
    float v=(coeff.x*wavelength+coeff.y)*wavelength+coeff.z;
    return clamp(0.5f*v*rsqrt(v*v+1.0f)+0.5f,0.0f,1.0f);
}

inline float curve_sample(device const float2* points, uint offset, uint count, float x)
{
    if (count==0) return 0.0f;
    if (x<=points[offset].x) return points[offset].y;
    if (x>=points[offset+count-1].x) return points[offset+count-1].y;
    uint lo=0, hi=count-1;
    while (hi-lo>1) { uint mid=(lo+hi)>>1; if (points[offset+mid].x<=x) lo=mid; else hi=mid; }
    float2 a=points[offset+lo], b=points[offset+hi];
    return mix(a.y,b.y,(x-a.x)/(b.x-a.x));
}

inline bool solve3(thread float A[3][3], float3 b, thread float3& x)
{
    float M[3][4];
    for (int r=0;r<3;++r) { for(int c=0;c<3;++c) M[r][c]=A[r][c]; M[r][3]=b[r]; }
    for (int c=0;c<3;++c) {
        int pivot=c;
        for(int r=c+1;r<3;++r) if(abs(M[r][c])>abs(M[pivot][c])) pivot=r;
        if(abs(M[pivot][c])<1e-20f) return false;
        if(pivot!=c) for(int k=0;k<4;++k) { float t=M[c][k]; M[c][k]=M[pivot][k]; M[pivot][k]=t; }
        for(int r=0;r<3;++r) if(r!=c) { float q=M[r][c]/M[c][c]; for(int k=c;k<4;++k) M[r][k]-=q*M[c][k]; }
    }
    for(int r=0;r<3;++r) x[r]=M[r][3]/M[r][r];
    return true;
}

// Metal uploads wavelength/R/G/B together; OpenCL keeps the canonical SoA.
// This is a bit-preserving transpose, not a resampling or quantization.
inline float4 rgb2spec_forward_sample(device const float* fwd,uint n,uint i)
{
#ifdef __METAL_VERSION__
    return ((device const float4*)fwd)[i];
#else
    return float4(fwd[i],fwd[n+i],fwd[2*n+i],fwd[3*n+i]);
#endif
}

inline float3 rgb_to_lab(float3 rgb, device const float* fwd, uint n)
{
    device const float* matrix=fwd+4*n;
    device const float* white=matrix+9;
    float3 xyz=float3(
        dot(rgb,float3(matrix[0],matrix[1],matrix[2]))/white[0],
        dot(rgb,float3(matrix[3],matrix[4],matrix[5]))/white[1],
        dot(rgb,float3(matrix[6],matrix[7],matrix[8]))/white[2]);
    float d=6.0f/29.0f, d3=d*d*d;
    float3 q;
    for(int i=0;i<3;++i) q[i]=xyz[i]>d3?pow(xyz[i],1.0f/3.0f):xyz[i]/(3.0f*d*d)+4.0f/29.0f;
    return float3(116.0f*q.y-16.0f,500.0f*(q.x-q.y),200.0f*(q.y-q.z));
}

inline float rgb2spec_cost(float3 c,float3 target_lab,device const float* fwd,uint n)
{
    device const float* weights=fwd+n;
    float3 rgb=float3(0.0f);
#ifdef __METAL_VERSION__
    #pragma clang loop unroll_count(8)
#endif
    for(uint i=0;i<n;++i) {
        float4 sample=rgb2spec_forward_sample(fwd,n,i);
        float s=spectrum(c,360.0f+470.0f*sample.x);
        rgb+=sample.yzw*s;
    }
    float3 residual=target_lab-rgb_to_lab(rgb,fwd,n);
    return dot(residual,residual);
}

inline float3 rgb2spec_optimize(float3 wavelength_coeff,float3 target,device const float* fwd,uint n)
{
    if(n==0) return wavelength_coeff;
    const float origin=360.0f, scale=1.0f/470.0f;
    float A=wavelength_coeff.x,B=wavelength_coeff.y,C=wavelength_coeff.z;
    float3 c=float3(A/(scale*scale),2.0f*A*origin/scale+B/scale,A*origin*origin+B*origin+C);
    device const float* weights=fwd+n;
    device const float* matrix=fwd+4*n;
    device const float* white=matrix+9;
    float3 reproduced=float3(0.0f);
#ifdef __METAL_VERSION__
    float3 base_rgb=float3(0.0f), d0=float3(0),d1=float3(0),d2=float3(0);
#else
    float dout[3][3]={{0,0,0},{0,0,0},{0,0,0}};
#endif
#ifdef __METAL_VERSION__
    #pragma clang loop unroll_count(8)
#endif
    for(uint i=0;i<n;++i) {
        float4 sample=rgb2spec_forward_sample(fwd,n,i);
        float l=sample.x, P=(c.x*l+c.y)*l+c.z, q=rsqrt(1.0f+P*P);
        float s=clamp(0.5f*P*q+0.5f,0.0f,1.0f), derivative=0.5f*q*q*q;
        float3 w=sample.yzw; reproduced+=w*s;
#ifdef __METAL_VERSION__
        // Accumulate the original wavelength-packet cost in the same pass,
        // retaining a separate polynomial and the original sample/add order.
        base_rgb+=w*spectrum(wavelength_coeff,360.0f+470.0f*l);
        float3 wd=w*derivative;
        d0+=wd*l*l;d1+=wd*l;d2+=wd;
#else
        for(int o=0;o<3;++o) { dout[o][0]+=w[o]*derivative*l*l; dout[o][1]+=w[o]*derivative*l; dout[o][2]+=w[o]*derivative; }
#endif
    }
#ifdef __METAL_VERSION__
    float dout[3][3]={{d0.x,d1.x,d2.x},{d0.y,d1.y,d2.y},{d0.z,d1.z,d2.z}};
#endif
    float3 relative=float3(
        dot(reproduced,float3(matrix[0],matrix[1],matrix[2]))/white[0],
        dot(reproduced,float3(matrix[3],matrix[4],matrix[5]))/white[1],
        dot(reproduced,float3(matrix[6],matrix[7],matrix[8]))/white[2]);
    float d=6.0f/29.0f, d3=d*d*d; float3 gradient;
    for(int i=0;i<3;++i) gradient[i]=relative[i]>d3?(1.0f/3.0f)/(pow(relative[i],2.0f/3.0f)*white[i]):1.0f/(3.0f*d*d*white[i]);
    float G[3][3]={{0,116.0f*gradient.y,0},{500.0f*gradient.x,-500.0f*gradient.y,0},{0,200.0f*gradient.y,-200.0f*gradient.z}};
    float lab_rgb[3][3];
    for(int a=0;a<3;++a) for(int b=0;b<3;++b) { lab_rgb[a][b]=0; for(int k=0;k<3;++k) lab_rgb[a][b]+=G[a][k]*matrix[k*3+b]; }
    float J[3][3];
    for(int a=0;a<3;++a) for(int b=0;b<3;++b) { J[a][b]=0; for(int k=0;k<3;++k) J[a][b]-=lab_rgb[a][k]*dout[k][b]; }
    float3 target_lab=rgb_to_lab(target,fwd,n), residual=target_lab-rgb_to_lab(reproduced,fwd,n);
    float normal[3][3]; float3 rhs=float3(0.0f);
    for(int a=0;a<3;++a) { for(int b=0;b<3;++b) { normal[a][b]=0; for(int k=0;k<3;++k) normal[a][b]+=J[k][a]*J[k][b]; } for(int k=0;k<3;++k) rhs[a]+=J[k][a]*residual[k]; }
    const float epsilon=1.1920928955078125e-7f;
    float largest=max(normal[0][0],max(normal[1][1],normal[2][2]));
    if(!(largest>0.0f)||!isfinite(largest))return wavelength_coeff;
    float3 diagonal=float3(sqrt(max(normal[0][0],largest*epsilon)),sqrt(max(normal[1][1],largest*epsilon)),sqrt(max(normal[2][2],largest*epsilon)));
    float3 right=rhs/diagonal;
#ifdef __METAL_VERSION__
    float3 base_residual=target_lab-rgb_to_lab(base_rgb,fwd,n);
    float base=dot(base_residual,base_residual);
#else
    float base=rgb2spec_cost(wavelength_coeff,target_lab,fwd,n);
#endif
    float lambda=sqrt(epsilon);
    for(int trial=0;trial<20;++trial) {
        float M[3][3]; for(int a=0;a<3;++a) for(int b=0;b<3;++b) M[a][b]=normal[a][b]/(diagonal[a]*diagonal[b])+(a==b?lambda:0.0f);
        float3 step;
        if(solve3(M,right,step)) {
            step/=diagonal;
            float bound=max(abs(step[2]),abs(step[0]+step[1]+step[2]));
            if(step[0]!=0.0f) {
                float extremum=-0.5f*step[1]/step[0];
                if(extremum>0.0f&&extremum<1.0f)bound=max(bound,abs((step[0]*extremum+step[1])*extremum+step[2]));
            }
            float3 candidate=c-step/max(1.0f,bound);
            float3 packet=float3(candidate.x*scale*scale,candidate.y*scale-2.0f*candidate.x*origin*scale*scale,
                candidate.z-candidate.y*origin*scale+candidate.x*(origin*scale)*(origin*scale));
            float cost=rgb2spec_cost(packet,target_lab,fwd,n);
            if(isfinite(cost)&&cost<base-8.0f*epsilon*(1.0f+base))return packet;
        }
        lambda*=10.0f;
    }
    return wavelength_coeff;
}

inline float3 measure_status(
    float3 coordinate, constant DirectParams& p,
    device const float4* density_data, device const float4* status_data,
    thread float J[3][3])
{
    float numerator[3]={0,0,0}, denominator[3]={0,0,0};
    float derivative[3][3]={{0,0,0},{0,0,0},{0,0,0}};
    float3 active=float3(1.0f);
    float3 amount=max(coordinate-p.minimum_negative_coordinate.xyz,0.0f);
    for(uint i=0;i<p.spectral_count;++i) {
        float4 d=density_data[i];
        if(d.x<0.0f) continue;
        float3 basis=float3(d.y,d.z,d.w);
        float raw_optical=d.x+dot(amount,basis);
        float optical=max(0.0f,raw_optical);
        float transmission=pow(10.0f,-optical);
        float3 weights=status_data[i].xyz;
        for(int o=0;o<3;++o) {
            float wt=weights[o]; denominator[o]+=wt; numerator[o]+=wt*transmission;
            for(int c=0;c<3;++c) derivative[o][c]+=raw_optical>=0.0f?wt*transmission*basis[c]*active[c]:0.0f;
        }
    }
    float3 measured;
    for(int o=0;o<3;++o) {
        measured[o]=-log10(max(numerator[o]/max(denominator[o],1e-20f),1e-20f));
        for(int c=0;c<3;++c) J[o][c]=derivative[o][c]/max(numerator[o],1e-20f);
    }
    return measured;
}

inline float3 calibrate_density(float3 target, constant DirectParams& p,
    device const float4* density_data, device const float4* status_data)
{
    float3 desired=max(p.calibration_zero_measured.xyz+target-p.calibration_zero_target.xyz,
                       p.calibration_minimum_status_m.xyz);
    float A0[3][3]={{p.calibration_jacobian_0.x,p.calibration_jacobian_0.y,p.calibration_jacobian_0.z},
                    {p.calibration_jacobian_1.x,p.calibration_jacobian_1.y,p.calibration_jacobian_1.z},
                    {p.calibration_jacobian_2.x,p.calibration_jacobian_2.y,p.calibration_jacobian_2.z}};
    float3 delta;
    if(!solve3(A0,desired-p.calibration_zero_measured.xyz,delta)) return target;
    float3 floor=p.minimum_negative_coordinate.xyz;
    float3 input=max(p.calibration_zero_target.xyz+delta,floor);
    for(int iteration=0;iteration<64;++iteration) {
        float J[3][3];
        float3 measured=measure_status(input,p,density_data,status_data,J);
        float3 residual=desired-measured;
        float normal[3][3];float3 rhs=float3(0.0f);
        for(int r=0;r<3;++r) {
            for(int c=0;c<3;++c) {normal[r][c]=0.0f;for(int o=0;o<3;++o) normal[r][c]+=J[o][r]*J[o][c];}
            for(int o=0;o<3;++o) rhs[r]+=J[o][r]*residual[o];
        }
        float3 projected=rhs;
        for(int c=0;c<3;++c) if(input[c]==floor[c]&&rhs[c]<0.0f) projected[c]=0.0f;
        if(max(max(abs(projected.x),abs(projected.y)),abs(projected.z))<2e-6f) break;
        for(int c=0;c<3;++c) normal[c][c]+=1e-5f;
        float3 update=float3(0.0f);float best=0.0f;
        for(int free_mask=0;free_mask<8;++free_mask) {
            float M[3][3];float3 right=rhs;
            for(int r=0;r<3;++r) for(int c=0;c<3;++c) M[r][c]=normal[r][c];
            for(int r=0;r<3;++r) if(!(free_mask&(1<<r))) {
                float fixed=floor[r]-input[r];
                for(int c=0;c<3;++c) if(free_mask&(1<<c)) right[c]-=normal[c][r]*fixed;
                for(int c=0;c<3;++c) M[r][c]=M[c][r]=0.0f;
                M[r][r]=1.0f;right[r]=fixed;
            }
            float3 step;
            if(!solve3(M,right,step)) continue;
            bool feasible=true;
            for(int c=0;c<3;++c) if((free_mask&(1<<c))&&input[c]+step[c]<floor[c]) feasible=false;
            if(!feasible) continue;
            float cost=-dot(rhs,step);
            for(int r=0;r<3;++r) for(int c=0;c<3;++c) cost+=0.5f*step[r]*normal[r][c]*step[c];
            if(cost<best) {best=cost;update=step;}
        }
        if(best>=0.0f) break;
        float scale=min(1.0f,0.5f/max(1e-20f,max(max(abs(update.x),abs(update.y)),abs(update.z))));
        bool accepted=false;
        for(int line=0;line<8;++line) {
            float3 candidate=max(input+scale*update,floor);
            float unused[3][3];float3 candidate_residual=desired-measure_status(candidate,p,density_data,status_data,unused);
            if(dot(candidate_residual,candidate_residual)<dot(residual,residual)) {input=candidate;accepted=true;break;}
            scale*=0.5f;
        }
        if(!accepted) break;
    }
    return input;
}

#ifdef FILMVIZ_SPLIT_CACHE
// Split cache (OFX render), compiled only into a second Metal library or OpenCL program with
// FILMVIZ_SPLIT_CACHE defined; the exact library and program preprocess to the unchanged exact
// kernels. The code below is written for both languages: tables are packed float triples
// (FILMVIZ_SPLIT_LOAD/STORE), vector conversions use FILMVIZ_SPLIT_* casts and kernels take their
// grid position through FILMVIZ_SPLIT_GID*.
//
// Negative exposure is degree-1 homogeneous in AP0 for positive luminance: reconstruction is
// normalised by luminance and the integrated spectrum is scaled back. It is therefore
// s * H(u,v), with s=r+g+b, u=r/s and v=b/s, tabulated once per negative stock as log10 H on a
// uniform u/v grid. Pixels outside that grid, with luminance at or below luminance_floor*s, or
// within edge_band*s of an AP0 channel crossing zero (where reconstruction changes too sharply
// for interpolation) use the exact path. calibrate_density depends only on the stock and the
// three Status-M densities; it is tabulated on a uniform density cube spanning the negative
// curves after push/pull, with exact fallback outside the cube. calibrate_print (Status-A print
// coordinates) depends only on the print stock and the three print densities; it is
// tabulated the same way on a cube spanning the print curves.
#ifdef __METAL_VERSION__
#define FILMVIZ_SPLIT_TABLE packed_float3
#define FILMVIZ_SPLIT_LOAD(t,i) float3((t)[i])
#define FILMVIZ_SPLIT_STORE(t,i,v) (t)[i]=packed_float3(v)
#define FILMVIZ_SPLIT_UINT2(v) uint2(v)
#define FILMVIZ_SPLIT_UINT3(v) uint3(v)
#define FILMVIZ_SPLIT_UINT3_SPLAT(v) uint3(v)
#define FILMVIZ_SPLIT_FLOAT2(v) float2(v)
#define FILMVIZ_SPLIT_FLOAT3(v) float3(v)
#define FILMVIZ_SPLIT_GID2 , uint2 split_gid [[thread_position_in_grid]]
#define FILMVIZ_SPLIT_GID3 , uint3 split_gid [[thread_position_in_grid]]
#define FILMVIZ_SPLIT_GID2_INIT uint2 gid=split_gid;
#define FILMVIZ_SPLIT_GID3_INIT uint3 gid=split_gid;
#else
#define FILMVIZ_SPLIT_TABLE float
#define FILMVIZ_SPLIT_LOAD(t,i) vload3((i),(t))
#define FILMVIZ_SPLIT_STORE(t,i,v) vstore3((v),(i),(t))
#define FILMVIZ_SPLIT_UINT2(v) convert_uint2(v)
#define FILMVIZ_SPLIT_UINT3(v) convert_uint3(v)
#define FILMVIZ_SPLIT_UINT3_SPLAT(v) ((uint3)(v))
#define FILMVIZ_SPLIT_FLOAT2(v) convert_float2(v)
#define FILMVIZ_SPLIT_FLOAT3(v) convert_float3(v)
#define FILMVIZ_SPLIT_GID2
#define FILMVIZ_SPLIT_GID3
#define FILMVIZ_SPLIT_GID2_INIT uint2 gid=(uint2)(get_global_id(0),get_global_id(1));
#define FILMVIZ_SPLIT_GID3_INIT uint3 gid=(uint3)(get_global_id(0),get_global_id(1),get_global_id(2));
#endif

typedef struct SplitCacheParams
{
    float4 chromaticity;
    float4 density_minimum;
    float4 density_maximum;
    uint negative_size; uint calibration_size; float edge_band; float luminance_floor;
    float4 print_minimum;
    float4 print_maximum;
    uint4 print_info; // x: print table size; y: first row/slice of a table-build slab
} SplitCacheParams;

// Returns the tabulated exposure in xyz with w = 1, or w = 0 when the exact path must be used.
inline float4 split_negative_exposure(device const FILMVIZ_SPLIT_TABLE* table, constant SplitCacheParams& split,
    float3 ap0)
{
    if(split.negative_size<2u) return float4(0.0f);
    // For nonpositive AP0, the exact reconstruction clamps all three records to
    // zero and uses the constant black polynomial. Skip its wavelength sum
    // only when the backend evaluates that spectrum to exactly zero.
    if(all(ap0<=0.0f)&&all(isfinite(ap0))&&spectrum(float3(0.0f,0.0f,-8192.0f),0.0f)==0.0f)
        return float4(0.0f,0.0f,0.0f,1.0f);
    float sum=ap0.x+ap0.y+ap0.z;
    if(!(sum>0.0f)||!isfinite(sum)) return float4(0.0f);
    float luminance=dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0);
    if(!(luminance>split.luminance_floor*sum)) return float4(0.0f);
    if(min(min(ap0.x,ap0.y),ap0.z)<split.edge_band*sum) return float4(0.0f);
    float2 q=(float2(ap0.x,ap0.z)/sum-split.chromaticity.xy)/(split.chromaticity.zw-split.chromaticity.xy);
    if(any(q<0.0f)||any(q>1.0f)) return float4(0.0f);
    uint n=split.negative_size;
    q*=float(n-1);
    uint2 i=min(FILMVIZ_SPLIT_UINT2(floor(q)),uint2(n-2)); float2 f=q-FILMVIZ_SPLIT_FLOAT2(i);
    float3 a=FILMVIZ_SPLIT_LOAD(table,i.y*n+i.x), b=FILMVIZ_SPLIT_LOAD(table,i.y*n+i.x+1);
    float3 c=FILMVIZ_SPLIT_LOAD(table,(i.y+1)*n+i.x), d=FILMVIZ_SPLIT_LOAD(table,(i.y+1)*n+i.x+1);
    return float4(sum*pow(float3(10.0f),mix(mix(a,b,f.x),mix(c,d,f.x),f.y)),1.0f);
}

inline float3 split_tetrahedral(device const FILMVIZ_SPLIT_TABLE* table, uint n, float3 q)
{
    q*=float(n-1);
    uint3 i=min(FILMVIZ_SPLIT_UINT3(floor(q)),FILMVIZ_SPLIT_UINT3_SPLAT(n-2)); float3 f=q-FILMVIZ_SPLIT_FLOAT3(i);
    #define FILMVIZ_SPLIT_AT(a,b,c) FILMVIZ_SPLIT_LOAD(table,((i.z+(c))*n+(i.y+(b)))*n+(i.x+(a)))
    float3 c000=FILMVIZ_SPLIT_AT(0,0,0), c111=FILMVIZ_SPLIT_AT(1,1,1);
    float3 result;
    if(f.x>=f.y&&f.y>=f.z) result=c000+f.x*(FILMVIZ_SPLIT_AT(1,0,0)-c000)+f.y*(FILMVIZ_SPLIT_AT(1,1,0)-FILMVIZ_SPLIT_AT(1,0,0))+f.z*(c111-FILMVIZ_SPLIT_AT(1,1,0));
    else if(f.x>=f.z&&f.z>f.y) result=c000+f.x*(FILMVIZ_SPLIT_AT(1,0,0)-c000)+f.z*(FILMVIZ_SPLIT_AT(1,0,1)-FILMVIZ_SPLIT_AT(1,0,0))+f.y*(c111-FILMVIZ_SPLIT_AT(1,0,1));
    else if(f.z>f.x&&f.x>=f.y) result=c000+f.z*(FILMVIZ_SPLIT_AT(0,0,1)-c000)+f.x*(FILMVIZ_SPLIT_AT(1,0,1)-FILMVIZ_SPLIT_AT(0,0,1))+f.y*(c111-FILMVIZ_SPLIT_AT(1,0,1));
    else if(f.y>f.x&&f.x>=f.z) result=c000+f.y*(FILMVIZ_SPLIT_AT(0,1,0)-c000)+f.x*(FILMVIZ_SPLIT_AT(1,1,0)-FILMVIZ_SPLIT_AT(0,1,0))+f.z*(c111-FILMVIZ_SPLIT_AT(1,1,0));
    else if(f.y>=f.z&&f.z>f.x) result=c000+f.y*(FILMVIZ_SPLIT_AT(0,1,0)-c000)+f.z*(FILMVIZ_SPLIT_AT(0,1,1)-FILMVIZ_SPLIT_AT(0,1,0))+f.x*(c111-FILMVIZ_SPLIT_AT(0,1,1));
    else result=c000+f.z*(FILMVIZ_SPLIT_AT(0,0,1)-c000)+f.y*(FILMVIZ_SPLIT_AT(0,1,1)-FILMVIZ_SPLIT_AT(0,0,1))+f.x*(c111-FILMVIZ_SPLIT_AT(0,1,1));
    #undef FILMVIZ_SPLIT_AT
    return result;
}

inline float3 split_calibrate(float3 target, constant DirectParams& p,
    device const float4* density_data, device const float4* status_data,
    device const FILMVIZ_SPLIT_TABLE* table, constant SplitCacheParams& split)
{
    float3 q=(target-split.density_minimum.xyz)/(split.density_maximum.xyz-split.density_minimum.xyz);
    if(split.calibration_size<2u||!(all(q>=0.0f)&&all(q<=1.0f))) return calibrate_density(target,p,density_data,status_data);
    return split_tetrahedral(table,split.calibration_size,q);
}

// Table builders: same reconstruction/integration as filmviz_prepare_exposure (without flash,
// which is added per pixel) and the exact calibrate_density, evaluated at the grid nodes.
kernel void filmviz_split_build_negative(
    device FILMVIZ_SPLIT_TABLE* table [[buffer(0)]],
    device const float4* negative_exposure_data [[buffer(1)]],
    device const float* rgb_scale [[buffer(2)]],
    device const float* rgb_data [[buffer(3)]],
    device const float* rgb_forward [[buffer(4)]],
    constant DirectParams& p [[buffer(5)]],
    constant SplitCacheParams& split [[buffer(6)]]
    FILMVIZ_SPLIT_GID2)
{
    FILMVIZ_SPLIT_GID2_INIT
    gid.y+=split.print_info.y;
    uint n=split.negative_size;
    if(gid.x>=n||gid.y>=n) return;
    float2 uv=mix(split.chromaticity.xy,split.chromaticity.zw,FILMVIZ_SPLIT_FLOAT2(gid)/float(n-1));
    float3 ap0=float3(uv.x,1.0f-uv.x-uv.y,uv.y);
    float luminance=dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0);
    float scene_scale=rgb2spec_scene_scale(ap0,luminance);
    float3 reconstruction=ap0/scene_scale;
    float spectrum_scale=max(1.0f,max(max(reconstruction.x,reconstruction.y),reconstruction.z));
    float3 coeff=rgb2spec_fetch(rgb_scale,rgb_data,p.rgb2spec_resolution,reconstruction/spectrum_scale);
    float3 rgb_target=clamp(reconstruction/spectrum_scale,0.0f,1.0f);
    if(!(rgb_target.x==rgb_target.y&&rgb_target.y==rgb_target.z))
        coeff=rgb2spec_optimize(coeff,rgb_target,rgb_forward,p.rgb2spec_forward_count);
    spectrum_scale*=scene_scale;
    float3 exposure=float3(0.0f);
    for(uint i=0;i<p.spectral_count;++i) {
        float4 s=negative_exposure_data[i];
        exposure+=s.yzw*(spectrum_scale*spectrum(coeff,s.x)
            * exp2(p.reserved_response[0]*(s.x-560.0f)/320.0f));
    }
    FILMVIZ_SPLIT_STORE(table,gid.y*n+gid.x,log10(max(exposure,float3(1e-30f))));
}

kernel void filmviz_split_build_calibration(
    device FILMVIZ_SPLIT_TABLE* table [[buffer(0)]],
    device const float4* negative_density_data [[buffer(1)]],
    device const float4* status_m_data [[buffer(2)]],
    constant DirectParams& p [[buffer(3)]],
    constant SplitCacheParams& split [[buffer(4)]]
    FILMVIZ_SPLIT_GID3)
{
    FILMVIZ_SPLIT_GID3_INIT
    // Built as a 2D grid over the cube's n*n rows (print_info.y is the slab's first row), so a
    // submission can hold less than one slice.
    uint n=split.calibration_size;
    uint row=gid.y+split.print_info.y;
    gid.y=row%n;gid.z=row/n;
    if(gid.x>=n||gid.y>=n||gid.z>=n) return;
    float3 density=mix(split.density_minimum.xyz,split.density_maximum.xyz,FILMVIZ_SPLIT_FLOAT3(gid)/float(n-1));
    FILMVIZ_SPLIT_STORE(table,(gid.z*n+gid.y)*n+gid.x,calibrate_density(density,p,negative_density_data,status_m_data));
}

// Inside filmviz_direct, density calibration reads the table bound at buffer 18 (print
// coordinate calibration, defined after calibrate_print, reads buffer 20).
#define calibrate_density(target,params,density,status) \
    split_calibrate(target,params,density,status,split_calibration_table,split)
#endif

inline float3 measure_print(float3 amount, constant DirectParams& p,
    device const float4* data, thread float J[3][3])
{
    device const float4* rows=data+p.spectral_count+3;
    float3 sums=float3(0.0f),denominator=float3(0.0f);
    for(int ch=0;ch<3;++ch)for(int j=0;j<3;++j)J[ch][j]=0.0f;
    for(uint i=0;i<p.print_coordinate_count;++i) {
        float3 basis=rows[2*i].xyz,weights=rows[2*i+1].xyz;
        float raw=dot(amount,basis);
        float3 power=weights*pow(10.0f,-max(0.0f,raw));
        sums+=power;denominator+=weights;
        if(raw>=0.0f)for(int ch=0;ch<3;++ch)for(int j=0;j<3;++j)J[ch][j]+=power[ch]*basis[j];
    }
    for(int ch=0;ch<3;++ch)for(int j=0;j<3;++j)J[ch][j]/=max(sums[ch],1e-20f);
    return -log10(max(sums/max(denominator,float3(1e-20f)),float3(1e-20f)));
}

// The Status-A print coordinate solve is split into a start and single iterations so the
// split-cache table build can run it in resumable passes (each GPU submission stays short)
// while calibrate_print executes exactly the same operations in one call.
inline bool print_solve_start(float3 desired, constant DirectParams& p,
    device const float4* density_data, thread float3* solution)
{
    device const float4* rows=density_data+p.spectral_count;
    float A0[3][3]={{rows[0].x,rows[0].y,rows[0].z},{rows[1].x,rows[1].y,rows[1].z},{rows[2].x,rows[2].y,rows[2].z}};
    float3 delta;
    if(!solve3(A0,desired,delta))return false;
    *solution=max(delta,float3(0.0f));
    return true;
}

// One bounded Gauss-Newton iteration; returns false once the solve has converged or stalled.
// Every early return leaves the coordinate unchanged; only an accepted step writes it back.
inline bool print_solve_step(float3 desired, constant DirectParams& p,
    device const float4* density_data, thread float3* solution)
{
    float3 floor=float3(0.0f);
    float3 input=*solution;
    {
        float J[3][3];
        float3 measured=measure_print(input,p,density_data,J);
        float3 residual=desired-measured;
        float normal[3][3];float3 rhs=float3(0.0f);
        for(int r=0;r<3;++r) {
            for(int c=0;c<3;++c) {normal[r][c]=0.0f;for(int o=0;o<3;++o) normal[r][c]+=J[o][r]*J[o][c];}
            for(int o=0;o<3;++o) rhs[r]+=J[o][r]*residual[o];
        }
        float3 projected=rhs;
        for(int c=0;c<3;++c) if(input[c]==floor[c]&&rhs[c]<0.0f) projected[c]=0.0f;
        if(max(max(abs(projected.x),abs(projected.y)),abs(projected.z))<2e-6f) return false;
        for(int c=0;c<3;++c) normal[c][c]+=1e-5f;
        float3 update=float3(0.0f);float best=0.0f;
        for(int free_mask=0;free_mask<8;++free_mask) {
            float M[3][3];float3 right=rhs;
            for(int r=0;r<3;++r) for(int c=0;c<3;++c) M[r][c]=normal[r][c];
            for(int r=0;r<3;++r) if(!(free_mask&(1<<r))) {
                float fixed=floor[r]-input[r];
                for(int c=0;c<3;++c) if(free_mask&(1<<c)) right[c]-=normal[c][r]*fixed;
                for(int c=0;c<3;++c) M[r][c]=M[c][r]=0.0f;
                M[r][r]=1.0f;right[r]=fixed;
            }
            float3 step;
            if(!solve3(M,right,step)) continue;
            bool feasible=true;
            for(int c=0;c<3;++c) if((free_mask&(1<<c))&&input[c]+step[c]<floor[c]) feasible=false;
            if(!feasible) continue;
            float cost=-dot(rhs,step);
            for(int r=0;r<3;++r) for(int c=0;c<3;++c) cost+=0.5f*step[r]*normal[r][c]*step[c];
            if(cost<best) {best=cost;update=step;}
        }
        if(best>=0.0f) return false;
        float scale=min(1.0f,0.5f/max(1e-20f,max(max(abs(update.x),abs(update.y)),abs(update.z))));
        bool accepted=false;
        for(int line=0;line<8;++line) {
            float3 candidate=max(input+scale*update,floor);
            float unused[3][3];float3 candidate_residual=desired-measure_print(candidate,p,density_data,unused);
            if(dot(candidate_residual,candidate_residual)<dot(residual,residual)) {input=candidate;accepted=true;break;}
            scale*=0.5f;
        }
        if(!accepted) return false;
    }
    *solution=input;
    return true;
}

inline float3 calibrate_print(float3 target, constant DirectParams& p,
    device const float4* density_data)
{
    float3 input;
    if(!print_solve_start(target,p,density_data,&input))return float3(0.0f);
    for(int iteration=0;iteration<64;++iteration)
        if(!print_solve_step(target,p,density_data,&input)) break;
    return input;
}


#ifdef FILMVIZ_SPLIT_CACHE
inline float3 split_calibrate_print(float3 target, constant DirectParams& p,
    device const float4* density_data, device const FILMVIZ_SPLIT_TABLE* table, constant SplitCacheParams& split)
{
    float3 q=(target-split.print_minimum.xyz)/(split.print_maximum.xyz-split.print_minimum.xyz);
    if(split.print_info.x<2u||!(all(q>=0.0f)&&all(q<=1.0f))) return calibrate_print(target,p,density_data);
    return split_tetrahedral(table,split.print_info.x,q);
}

// Resumable print coordinate solve: each submission runs iterations [print_info.z, print_info.w)
// for one slab and keeps each cell's coordinate in state (w: 0 running, 1 finished). The last
// pass (w == 64) stores the table, so the result equals calibrate_print for every cell.
kernel void filmviz_split_build_print(
    device FILMVIZ_SPLIT_TABLE* table [[buffer(0)]],
    device const float4* print_density_data [[buffer(1)]],
    constant DirectParams& p [[buffer(2)]],
    constant SplitCacheParams& split [[buffer(3)]],
    device float4* state [[buffer(4)]]
    FILMVIZ_SPLIT_GID3)
{
    FILMVIZ_SPLIT_GID3_INIT
    gid.z+=split.print_info.y;
    uint n=split.print_info.x;
    if(gid.x>=n||gid.y>=n||gid.z>=n) return;
    uint index=(gid.z*n+gid.y)*n+gid.x;
    float3 density=mix(split.print_minimum.xyz,split.print_maximum.xyz,FILMVIZ_SPLIT_FLOAT3(gid)/float(n-1));
    float3 input;
    bool running;
    if(split.print_info.z==0u) {
        running=print_solve_start(density,p,print_density_data,&input);
        if(!running) input=float3(0.0f);
    } else {
        float4 saved=state[index];
        input=saved.xyz;
        running=saved.w==0.0f;
    }
    for(uint iteration=split.print_info.z;running&&iteration<split.print_info.w;++iteration)
        running=print_solve_step(density,p,print_density_data,&input);
    if(split.print_info.w>=64u) FILMVIZ_SPLIT_STORE(table,index,input);
    else state[index]=float4(input,running?0.0f:1.0f);
}

#define calibrate_print(target,params,data) \
    split_calibrate_print(target,params,data,split_print_table,split)
#endif

inline float smooth_step(float a,float b,float x) { float t=clamp((x-a)/(b-a),0.0f,1.0f); return t*t*(3.0f-2.0f*t); }

inline float3 color_response(float3 coordinate, constant DirectParams& p)
{
    float amount=1.5f*(1.0f+clamp(p.color_density,-4.0f,4.0f)/4.0f);
    if(amount<=0.0f || p.response_response_amount==0.0f) return coordinate;
    float3 n=(coordinate-p.minimum_negative_coordinate.xyz)/p.neutral_negative_increment.xyz;
    float neutral=(n.x+n.y+n.z)/3.0f;
    float3 chroma=n-neutral;
    float magnitude=sqrt(dot(chroma,chroma)/3.0f);
    float density_position=p.response_density_center==1.25f && p.response_density_width==1.0f
        ?neutral:(neutral-p.response_density_center)/p.response_density_width+1.25f;
    float envelope=smooth_step(0.0f,0.20f,density_position)*(1.0f-smooth_step(1.75f,2.50f,density_position));
    float compression=p.response_chroma_compression*amount*envelope;
    float angle=p.response_warm_hue_center*0.017453292519943295f;
    float3 axis=float3(0.40824829f*cos(angle)+0.70710678f*sin(angle),
                      0.40824829f*cos(angle)-0.70710678f*sin(angle),-0.81649658f*cos(angle));
    float length=sqrt(dot(chroma,chroma));
    float direction=length>1e-6f?dot(chroma,axis)/length:0.0f;
    if(p.response_warm_hue_width!=1.0f)
        direction=cos(min(3.14159265f,acos(clamp(direction,-1.0f,1.0f))/p.response_warm_hue_width));
    float warm_hue=smooth_step(0.15f,0.90f,direction);
    float warm_density=smooth_step(0.30f,0.60f,density_position)*(1.0f-smooth_step(1.40f,2.00f,density_position));
    float warm_chroma=smooth_step(0.02f,0.08f,magnitude)*(1.0f-smooth_step(0.35f,0.75f,magnitude));
    float warm=warm_hue*warm_density*warm_chroma;
    compression*=1.0f-p.response_warm_protection*warm;
    float scale=1.0f/(1.0f+compression*magnitude/p.response_chroma_knee);
    float depth=0.08f*p.color_depth*amount*envelope*magnitude/(magnitude+p.response_chroma_knee);
    float3 guided=chroma;
    float guidance=0.15f*warm;
    if(guidance>0.0f && length>1e-6f) {
        float3 mixed=mix(chroma,axis*length,guidance);
        float mixed_length=sqrt(dot(mixed,mixed)); if(mixed_length>1e-6f) guided=mixed*(length/mixed_length);
    }
    float rotation=p.response_warm_hue_shift*0.017453292519943295f*warm;
    if(rotation!=0.0f && length>1e-6f) {
        float3 tangent=float3(guided.y-guided.z,guided.z-guided.x,guided.x-guided.y)*0.577350269f;
        guided=cos(rotation)*guided+sin(rotation)*tangent;
    }
    float3 result=max(p.minimum_negative_coordinate.xyz,
               p.minimum_negative_coordinate.xyz+((neutral-depth)+scale*guided)*p.neutral_negative_increment.xyz);
    return p.response_response_amount==1.0f?result:coordinate+p.response_response_amount*(result-coordinate);
}

inline float blackbody_relative(float wavelength_nm,float temperature)
{
    const float reference=560.0f, c2=1.438776877e7f;
    float ratio=reference/wavelength_nm;
    return pow(ratio,5.0f)*(exp(c2/(reference*temperature))-1.0f)
        /(exp(c2/(wavelength_nm*temperature))-1.0f);
}

inline float3 ap0_to_rec709(float3 ap0)
{
    return float3(
        2.5216862f*ap0.x-1.1341309f*ap0.y-0.3875553f*ap0.z,
       -0.2764799f*ap0.x+1.3727191f*ap0.y-0.0962392f*ap0.z,
       -0.0153781f*ap0.x-0.1529753f*ap0.y+1.1683534f*ap0.z);
}

inline float3 gamut_compress(float3 rgb)
{
    float l=dot(float3(0.2126390059f,0.7151686788f,0.0721923154f),rgb);
    if(!isfinite(l)||l<=1e-6f||l>=1.0f-1e-6f) return rgb;
    float scale=1.0f, low=min(min(rgb.x,rgb.y),rgb.z)/l;
    if(low<0.1f) { float mapped=0.1f*exp((low-0.1f)/0.1f); scale=min(scale,(1.0f-mapped)/(1.0f-low)); }
    float high=(1.0f-max(max(rgb.x,rgb.y),rgb.z))/(1.0f-l);
    if(high<0.1f) { float mapped=0.1f*exp((high-0.1f)/0.1f); scale=min(scale,(1.0f-mapped)/(1.0f-high)); }
    return l+scale*(rgb-l);
}

inline uint mix_bits(uint value)
{
    value^=value>>16; value*=0x7feb352du; value^=value>>15;
    value*=0x846ca68bu; value^=value>>16; return value;
}

inline float normal_sample(uint seed,int x,int y,int stage,int channel)
{
    uint key=seed^mix_bits(uint(x)+0x9e3779b9u)^mix_bits(uint(y)+0x85ebca6bu)
        ^mix_bits(uint(stage)*0xc2b2ae35u+uint(channel));
    float u1=max((float(mix_bits(key)&0x00ffffffu)+0.5f)/16777216.0f,1e-7f);
    float u2=(float(mix_bits(key^0x68bc21ebu)&0x00ffffffu)+0.5f)/16777216.0f;
    return sqrt(-2.0f*log(u1))*cos(6.283185307179586f*u2);
}

inline float hat_integral(float x)
{
    if(x<=-1.0f) return 0.0f;
    if(x<0.0f) return 0.5f*(x+1.0f)*(x+1.0f);
    if(x<1.0f) return 1.0f-0.5f*(1.0f-x)*(1.0f-x);
    return 1.0f;
}
inline float aperture_energy(float width)
{
    if(width>=2.0f) return 1.0f/width-7.0f/(15.0f*width*width);
    if(width>=1.0f) {
        float u=2.0f-width;
        return (width-7.0f/15.0f+u*u*u*u*u/60.0f)/(width*width);
    }
    return 2.0f/3.0f-width*width/6.0f+width*width*width/20.0f;
}
inline float texture_band(uint seed,int x,int y,int stage,int channel,float scale)
{
    float footprint=1.0f/scale;
    if(footprint>8.0f) return normal_sample(seed,x,y,stage,channel)*aperture_energy(footprint);
    float px=(float(x)+0.5f)/scale+0.37f,py=(float(y)+0.5f)/scale+0.61f;
    float lx=px-0.5f*footprint,hx=px+0.5f*footprint;
    float ly=py-0.5f*footprint,hy=py+0.5f*footprint;
    float value=0.0f;
    for(int j=int(floor(ly));j<=int(ceil(hy));++j) {
        float wy=(hat_integral(hy-float(j))-hat_integral(ly-float(j)))/footprint;
        for(int i=int(floor(lx));i<=int(ceil(hx));++i) {
            float wx=(hat_integral(hx-float(i))-hat_integral(lx-float(i)))/footprint;
            value+=wx*wy*normal_sample(seed,i,j,stage,channel);
        }
    }
    return value;
}
inline float texture_field(uint seed,int x,int y,int stage,int channel,constant DirectParams& p)
{
    bool print=stage==1;
    float fine_scale=p.grain_size*(print?0.50f:0.85f);
    float coarse_scale=p.grain_size*(print?1.10f:1.80f);
    float fine=texture_band(seed^0xa511e9b3u,x,y,stage,channel,fine_scale);
    float coarse=texture_band(seed^0x63d83595u,x,y,stage,channel,coarse_scale);
    float fine_norm=1.0f/aperture_energy(p.grain_reference_aperture_pixels/fine_scale);
    float coarse_norm=1.0f/aperture_energy(p.grain_reference_aperture_pixels/coarse_scale);
    return (print?0.948683298f:0.866025404f)*fine_norm*fine
         +(print?0.316227766f:0.5f)*coarse_norm*coarse;
}
inline float spatial_normal(uint seed,int x,int y,int stage,int channel,constant DirectParams& p)
{
    float shared=texture_field(seed,x,y,stage,3,p);
    float independent=texture_field(seed,x,y,stage,channel,p);
    return 0.9f*shared+0.435889894f*independent;
}

inline float3 granularity_sigma(device const float4* samples,uint count,float3 density,float minimum,float maximum)
{
    float3 result;
    for(int c=0;c<3;++c) {
        float position=clamp((density[c]-minimum)/(maximum-minimum),0.0f,1.0f)*float(count-1);
        uint lo=min(uint(floor(position)),count-2), hi=lo+1;
        result[c]=mix(samples[lo][c],samples[hi][c],position-float(lo));
    }
    return result;
}

kernel void filmviz_direct(
    device const uchar* source [[buffer(0)]], device uchar* destination [[buffer(1)]],
    device const float4* negative_exposure_data [[buffer(2)]],
    device const float4* negative_density_data [[buffer(3)]],
    device const float4* status_m_data [[buffer(4)]],
    device const float4* print_exposure_data [[buffer(5)]],
    device const float4* print_density_data [[buffer(6)]],
    device const float4* viewer_data [[buffer(7)]],
    device const float2* curves [[buffer(8)]],
    device const float* rgb_scale [[buffer(9)]],
    device const float* rgb_data [[buffer(10)]],
    device const float* rgb_forward [[buffer(11)]],
    device const float4* negative_granularity [[buffer(12)]],
    device const float4* print_granularity [[buffer(13)]],
    constant DirectParams& p [[buffer(14)]],
    device const float4* prepared_exposure [[buffer(15)]],
    device float4* negative_residual [[buffer(16)]],
    device float4* print_residual [[buffer(17)]]
#ifdef FILMVIZ_SPLIT_CACHE
    , device const FILMVIZ_SPLIT_TABLE* split_calibration_table [[buffer(18)]]
    , constant SplitCacheParams& split [[buffer(19)]]
    , device const FILMVIZ_SPLIT_TABLE* split_print_table [[buffer(20)]]
#endif
    , uint2 gid [[thread_position_in_grid]])
{
    int x=p.render_x1+int(gid.x), y=p.render_y1+int(gid.y);
    if(x>=p.render_x2||y>=p.render_y2) return;
    float4 src=read_pixel(source,p.source_row_bytes,x,y,p.source_x1,p.source_y1);
    float3 negative_exposure=float3(0.0f);
    if(FILMVIZ_PREPARED(p)) {
        uint width=uint(p.source_x2-p.source_x1);
        negative_exposure=prepared_exposure[uint(y-p.source_y1)*width+uint(x-p.source_x1)].xyz;
    } else {
        float3 ap0=p.input_profile==1u?src.xyz:filmviz_ocio_input(src).xyz;
        if(p.reserved_response[1]==6.0f) {
            write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(ap0,src.w));return;
        }
        float luminance=dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0);
        float scene_scale=rgb2spec_scene_scale(ap0,luminance);
        float3 reconstruction=ap0/scene_scale;
        float spectrum_scale=max(1.0f,max(max(reconstruction.x,reconstruction.y),reconstruction.z));
        float3 coeff=rgb2spec_fetch(rgb_scale,rgb_data,p.rgb2spec_resolution,reconstruction/spectrum_scale);
        if(p.reserved_response[1]==4.0f) {
            write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(coeff,src.w));return;
        }
        float3 rgb_target=clamp(reconstruction/spectrum_scale,0.0f,1.0f);
        if(!(rgb_target.x==rgb_target.y && rgb_target.y==rgb_target.z))
            coeff=rgb2spec_optimize(coeff,rgb_target,rgb_forward,p.rgb2spec_forward_count);
        if(p.reserved_response[1]==5.0f) {
            write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(coeff,src.w));return;
        }
        spectrum_scale*=scene_scale;
        for(uint i=0;i<p.spectral_count;++i) {
            float4 s=negative_exposure_data[i];
            negative_exposure+=s.yzw*(spectrum_scale*spectrum(coeff,s.x)
                * exp2(p.reserved_response[0]*(s.x-560.0f)/320.0f));
        }
        float3 reference_flash=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
        negative_exposure+=reference_flash*(p.negative_flash_percent*0.01f);
    }
    float3 reference=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
    if(p.reserved_response[1]==1.0f) {
        write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(negative_exposure,src.w));return;
    }
    float3 log_exposure=p.negative_zero_stop_log_exposure+(p.reserved_header0==1u?0.0f:0.301029995664f*p.exposure_stops)+log10(max(negative_exposure,float3(1e-20f))/max(reference,float3(1e-20f)));
    float3 negative_status=float3(
        curve_sample(curves,p.curve_negative_01.x,p.curve_negative_01.y,log_exposure.x),
        curve_sample(curves,p.curve_negative_01.z,p.curve_negative_01.w,log_exposure.y),
        curve_sample(curves,p.curve_negative_2_print_0.x,p.curve_negative_2_print_0.y,log_exposure.z));
    float3 reversal_amount=float3(0.0f);
    if(FILMVIZ_PRINT_ROUTE(p)==3u) {
        reversal_amount=float3(curve_sample(curves,p.curve_negative_2_print_0.z,p.curve_negative_2_print_0.w,log_exposure.x),
            curve_sample(curves,p.curve_print_12.x,p.curve_print_12.y,log_exposure.y),
            curve_sample(curves,p.curve_print_12.z,p.curve_print_12.w,log_exposure.z));
        if(FILMVIZ_NEGATIVE_GRAIN(p)) {
            float unused[3][3];negative_status=measure_print(reversal_amount,p,print_density_data,unused);
        }
    }
    float contrast=exp2(0.2f*p.push_pull_stops);
    negative_status=p.reference_negative_density.xyz+contrast*(negative_status-p.reference_negative_density.xyz);
    bool use_grain=FILMVIZ_GRAIN(p);
    float3 ns=granularity_sigma(negative_granularity,p.granularity_count,negative_status,p.granularity_density_min,p.granularity_density_max);
    float3 negative_noise=float3(0.0f),print_noise=float3(0.0f);
    if(p.reserved_response[1]>=2.0f) {
        float3 diagnostic=p.reserved_response[1]==2.0f?negative_status:calibrate_density(negative_status,p,negative_density_data,status_m_data);
        write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(diagnostic,src.w));return;
    }
    if(FILMVIZ_NEGATIVE_GRAIN(p)) for(int c=0;c<3;++c)
        negative_noise[c]=p.negative_grain*ns[c]*spatial_normal(p.frame_seed,x,y,0,c,p);
    if(FILMVIZ_NEGATIVE_ROUTE(p)!=0u) {
        float base_signal, noisy_signal;
        if(FILMVIZ_PRINT_ROUTE(p)!=0u) {
            float light=(p.printer_light_blue+p.printer_light_master-25.0f)*0.025f;
            float base_log=p.print_target_log_exposure.x
                +log10(pow(10.0f,p.reference_negative_density.x-negative_status.x)
                    +p.print_flash_percent*0.01f)+light;
            float noisy_log=p.print_target_log_exposure.x
                +log10(pow(10.0f,p.reference_negative_density.x-negative_status.x-negative_noise.x)
                    +p.print_flash_percent*0.01f)+light;
            float base_density=curve_sample(curves,p.curve_negative_2_print_0.z,
                p.curve_negative_2_print_0.w,base_log);
            float noisy_density=curve_sample(curves,p.curve_negative_2_print_0.z,
                p.curve_negative_2_print_0.w,noisy_log);
            base_signal=pow(10.0f,-(base_density-p.calibration_minimum_status_m.x));
            noisy_signal=pow(10.0f,-(noisy_density-p.calibration_minimum_status_m.x));
        } else if(FILMVIZ_NEGATIVE_ROUTE(p)==2u) {
            base_signal=pow(10.0f,-max(0.0f,negative_status.x));
            noisy_signal=pow(10.0f,-max(0.0f,negative_status.x+negative_noise.x));
        } else {
            base_signal=p.middle_gray*pow(10.0f,negative_status.x-p.reference_negative_density.x);
            noisy_signal=p.middle_gray*pow(10.0f,
                negative_status.x+negative_noise.x-p.reference_negative_density.x);
        }
        float3 base=float3(max(base_signal,0.0f));
        float3 output=p.output_profile==1
            ?pow(max(gamut_compress(ap0_to_rec709(base)),0.0f),float3(1.0f/2.4f)):base;
        if(use_grain) {
            uint width=uint(p.render_x2-p.render_x1);
            uint index=uint(y-p.render_y1)*width+uint(x-p.render_x1);
            negative_residual[index]=float4(float3(max(noisy_signal,0.0f))-base,0.0f);
            print_residual[index]=float4(0.0f);
        }
        write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(output,src.w));
        return;
    }
    uint negative_first=0,negative_last=p.spectral_count-1;
    while(negative_first<negative_last&&negative_density_data[negative_first].x<0.0f) ++negative_first;
    while(negative_last>negative_first&&negative_density_data[negative_last].x<0.0f) --negative_last;
    float3 outputs[3];
    float3 baseline_print_record=float3(0.0f);
    for(int pass=0;pass<(use_grain?3:1);++pass) {
        if((pass==1&&!FILMVIZ_NEGATIVE_GRAIN(p))||(pass==2&&!FILMVIZ_PRINT_GRAIN(p))) {
            outputs[pass]=outputs[0]; continue;
        }
        if(FILMVIZ_PRINT_ROUTE(p)==3u) {
            if(pass==2){outputs[pass]=outputs[0];continue;}
            float3 amount=pass==1?calibrate_print(negative_status+negative_noise,p,print_density_data):reversal_amount;
            float3 viewed=float3(0.0f);
            for(uint i=0;i<p.spectral_count;++i) {
                if(print_density_data[i].w<0.0f)continue;
                viewed+=viewer_data[i].xyz*pow(10.0f,-max(0.0f,dot(amount,print_density_data[i].xyz)));
            }
            outputs[pass]=p.output_profile==1?pow(max(gamut_compress(ap0_to_rec709(viewed)),0.0f),float3(1.0f/2.4f)):viewed;
            continue;
        }
        if(FILMVIZ_PRINT_ROUTE(p)==2u) {
            float3 coordinate=color_response(calibrate_density(negative_status+(pass==1?negative_noise:float3(0.0f)),p,negative_density_data,status_m_data),p);
            float3 reference_coordinate=p.minimum_negative_coordinate.xyz+p.neutral_negative_increment.xyz;
            outputs[pass]=p.middle_gray*pow(float3(10.0f),coordinate-reference_coordinate);
            if(pass==2) outputs[pass]=outputs[0];
            continue;
        }
        float3 print_record;
        if(pass==2) {
            print_record=baseline_print_record+print_noise;
        } else {
            float3 perturbed_status=negative_status+(pass==1?negative_noise:float3(0.0f));
            float3 coordinate=color_response(calibrate_density(perturbed_status,p,negative_density_data,status_m_data),p);
            float3 dye_amount=max(coordinate-p.minimum_negative_coordinate.xyz,0.0f);
            float bypass_scale=0.14f*clamp(p.negative_bleach_bypass,0.0f,1.0f);
            if(bypass_scale>0.0f) for(uint i=0;i<p.spectral_count;++i) {
                float4 d=negative_density_data[i]; if(d.x<0.0f) continue; float density=max(0.0f,d.x+dot(dye_amount,d.yzw));
                float shape=1.0f-2.0f*float(i-negative_first)/float(max(negative_last-negative_first,1u));
                if(shape<0.0f) bypass_scale=min(bypass_scale,density/-shape);
            }
            float3 print_exposure=float3(0.0f), print_reference=float3(0.0f);
            float3 apd_signal=float3(0.0f);
            for(uint i=0;i<p.spectral_count;++i) {
                float4 d=negative_density_data[i];
                if(d.x<0.0f) continue;
                float density=max(0.0f,d.x+dot(dye_amount,d.yzw));
                float shape=1.0f-2.0f*float(i-negative_first)/float(max(negative_last-negative_first,1u));
                float transmission=pow(10.0f,-max(0.0f,density+bypass_scale*shape));
                if(FILMVIZ_PRINT_ROUTE(p)>=4u) {
                    apd_signal+=viewer_data[i].xyz*transmission;
                    continue;
                }
                float4 pe=print_exposure_data[i];
                if(pe.w<=0.0f) transmission=0.0f;
                float printer=blackbody_relative(p.wavelength_min_nm+float(i)*p.wavelength_step_nm,p.printer_temperature);
                print_exposure+=pe.xyz*(printer*transmission);
                print_reference+=pe.xyz*(printer*pe.w);
            }
            if(FILMVIZ_PRINT_ROUTE(p)>=4u) {
                float3 density_above_base=-log10(max(apd_signal,float3(1e-20f)));
                bool ten_bit=FILMVIZ_PRINT_ROUTE(p)==5u;
                float scale=ten_bit?500.0f:8000.0f, base_code=ten_bit?95.0f:1520.0f;
                float max_code=ten_bit?1023.0f:65535.0f;
                float3 code=floor(base_code+scale*float3(1.0f,0.92f,0.95f)*density_above_base+0.5f);
                write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,
                            float4(clamp(code,0.0f,max_code)/max_code,src.w));
                return;
            }
            print_exposure+=print_reference*(p.print_flash_percent*0.01f);
            float3 lights=float3(p.printer_light_red,p.printer_light_green,p.printer_light_blue)+p.printer_light_master;
            float3 print_log=log10(max(print_exposure,float3(1e-20f))/max(print_reference,float3(1e-20f)))
                +p.print_target_log_exposure.xyz+(lights-25.0f)*0.025f;
            print_record=float3(
                curve_sample(curves,p.curve_negative_2_print_0.z,p.curve_negative_2_print_0.w,print_log.x),
                curve_sample(curves,p.curve_print_12.x,p.curve_print_12.y,print_log.y),
                curve_sample(curves,p.curve_print_12.z,p.curve_print_12.w,print_log.z));
            if(pass==0) baseline_print_record=print_record;
            if(pass==0&&FILMVIZ_PRINT_GRAIN(p)) {
                float3 ps=granularity_sigma(print_granularity,p.granularity_count,print_record,p.granularity_density_min,p.granularity_density_max);
                for(int c=0;c<3;++c) print_noise[c]=p.print_grain*ps[c]*spatial_normal(p.frame_seed,x,y,1,c,p);
            }
        }
        float3 print_amount=p.print_coordinate_count?calibrate_print(print_record,p,print_density_data):print_record;
        float mean_density=0.0f;uint supported_print_count=0u;
        for(uint i=0;i<p.spectral_count;++i) {
            if(print_density_data[i].w<0.0f)continue;
            ++supported_print_count;
            float density=dot(print_amount,print_density_data[i].xyz);
            mean_density+=(pass==2||p.print_coordinate_count)?max(0.0f,density):density;
        }
        mean_density/=float(max(supported_print_count,1u));
        float chroma_scale=1.0f-0.8f*clamp(p.print_bleach_bypass,0.0f,1.0f);
        float3 viewed=float3(0.0f);
        for(uint i=0;i<p.spectral_count;++i) {
            if(print_density_data[i].w<0.0f)continue;
            float density=dot(print_amount,print_density_data[i].xyz);
            if(pass==2||p.print_coordinate_count) density=max(0.0f,density);
            density=mean_density+chroma_scale*(density-mean_density);
            viewed+=viewer_data[i].xyz*pow(10.0f,-density);
        }
        float3 converted=viewed;
        if(p.output_profile==1) converted=pow(max(gamut_compress(ap0_to_rec709(viewed)),0.0f),float3(1.0f/2.4f));
        outputs[pass]=converted;
    }
    if(use_grain) {
        uint width=uint(p.render_x2-p.render_x1);
        uint index=uint(y-p.render_y1)*width+uint(x-p.render_x1);
        float3 base=p.output_profile==1?pow(max(outputs[0],0.0f),float3(2.4f)):outputs[0];
        float3 neg=p.output_profile==1?pow(max(outputs[1],0.0f),float3(2.4f)):outputs[1];
        float3 prt=p.output_profile==1?pow(max(outputs[2],0.0f),float3(2.4f)):outputs[2];
        float3 denominator=max(base,1e-6f);
        float3 ng=clamp(log(max(neg,1e-6f)/denominator),-2.0f,2.0f);
        float3 pg=clamp(log(max(prt,1e-6f)/denominator),-2.0f,2.0f);
        negative_residual[index]=float4(max(base,0.0f)*(exp(ng)-1.0f),0.0f);
        print_residual[index]=float4(max(base,0.0f)*(exp(pg)-1.0f),0.0f);
    }
    write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,float4(outputs[0],src.w));
}

// Exposure before camera adjustment, with the same flash applied to cached and exact pixels.
inline float3 prepare_exact_exposure(float3 ap0, device const float4* negative_exposure_data,
    device const float* rgb_scale, device const float* rgb_data, device const float* rgb_forward,
    constant DirectParams& p)
{
    float luminance=dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0);
    float scene_scale=rgb2spec_scene_scale(ap0,luminance);
    float3 reconstruction=ap0/scene_scale;
    float spectrum_scale=max(1.0f,max(max(reconstruction.x,reconstruction.y),reconstruction.z));
    float3 coeff=rgb2spec_fetch(rgb_scale,rgb_data,p.rgb2spec_resolution,reconstruction/spectrum_scale);
    float3 rgb_target=clamp(reconstruction/spectrum_scale,0.0f,1.0f);
    if(!(rgb_target.x==rgb_target.y&&rgb_target.y==rgb_target.z))
        coeff=rgb2spec_optimize(coeff,rgb_target,rgb_forward,p.rgb2spec_forward_count);
    spectrum_scale*=scene_scale;
    float3 exposure=float3(0.0f);
    for(uint i=0;i<p.spectral_count;++i) {
        float4 s=negative_exposure_data[i];
        exposure+=s.yzw*(spectrum_scale*spectrum(coeff,s.x)
            * exp2(p.reserved_response[0]*(s.x-560.0f)/320.0f));
    }
    float3 reference=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
    exposure+=reference*(p.negative_flash_percent*0.01f);
    return exposure;
}

kernel void filmviz_prepare_exposure(
    device const uchar* source [[buffer(0)]],
    device float4* exposure_output [[buffer(1)]],

    device const float4* negative_exposure_data [[buffer(3)]],
    device const float* rgb_scale [[buffer(4)]],
    device const float* rgb_data [[buffer(5)]],
    device const float* rgb_forward [[buffer(6)]],
    constant DirectParams& p [[buffer(7)]],
    constant SpatialParams& spatial [[buffer(8)]]
#ifdef FILMVIZ_SPLIT_CACHE
    , device const FILMVIZ_SPLIT_TABLE* split_negative_table [[buffer(9)]]
    , constant SplitCacheParams& split [[buffer(10)]]
#ifdef __METAL_VERSION__
    , device atomic_uint* fallback_count [[buffer(11)]]
    , device uint* fallback_pixels [[buffer(12)]]
#endif
#endif
    ,
    uint2 gid [[thread_position_in_grid]])
{
    if(gid.x>=spatial.width||gid.y>=spatial.height) return;
    int x=p.source_x1+int(gid.x), y=p.source_y1+int(gid.y);
    float4 src=read_pixel(source,p.source_row_bytes,x,y,p.source_x1,p.source_y1);
    float3 ap0=p.input_profile==1u?src.xyz:filmviz_ocio_input(src).xyz;
#ifdef FILMVIZ_SPLIT_CACHE
    {
        float4 cached=split_negative_exposure(split_negative_table,split,ap0);
        if(cached.w>0.0f) {
            float3 flash=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
            exposure_output[gid.y*spatial.width+gid.x]=float4(cached.xyz+flash*(p.negative_flash_percent*0.01f),src.w);
            return;
        }
#ifdef __METAL_VERSION__
        // Group cache misses in a second pass so isolated signed pixels do not
        // run the spectral solver in otherwise fast threadgroups.
        uint pixel=gid.y*spatial.width+gid.x;
        exposure_output[pixel]=float4(ap0,src.w);
        uint slot=atomic_fetch_add_explicit(fallback_count,1u,memory_order_relaxed);
        fallback_pixels[slot]=pixel;
        return;
#endif
    }
#endif
    float3 exposure=prepare_exact_exposure(ap0,negative_exposure_data,rgb_scale,rgb_data,rgb_forward,p);
    exposure_output[gid.y*spatial.width+gid.x]=float4(exposure,src.w);
}

#if defined(FILMVIZ_SPLIT_CACHE) && defined(__METAL_VERSION__)
kernel void filmviz_prepare_exposure_fallback(
    device float4* exposure_output [[buffer(1)]],
    device const float4* negative_exposure_data [[buffer(3)]],
    device const float* rgb_scale [[buffer(4)]],
    device const float* rgb_data [[buffer(5)]],
    device const float* rgb_forward [[buffer(6)]],
    constant DirectParams& p [[buffer(7)]],
    constant SpatialParams& spatial [[buffer(8)]],
    device atomic_uint* fallback_count [[buffer(11)]],
    device const uint* fallback_pixels [[buffer(12)]],
    uint2 gid [[thread_position_in_grid]])
{
    uint slot=gid.y*spatial.width+gid.x;
    if(slot>=atomic_load_explicit(fallback_count,memory_order_relaxed)) return;
    uint pixel=fallback_pixels[slot];
    float4 src=exposure_output[pixel];
    float3 exposure=prepare_exact_exposure(src.xyz,negative_exposure_data,rgb_scale,rgb_data,rgb_forward,p);
    exposure_output[pixel]=float4(exposure,src.w);
}
#endif

kernel void filmviz_prepare_halation(
    device const uchar* source [[buffer(0)]],
    device float4* exposure_output [[buffer(1)]],
    device float4* highlight_output [[buffer(2)]],
    device const float4* negative_exposure_data [[buffer(3)]],
    device const float* rgb_scale [[buffer(4)]],
    device const float* rgb_data [[buffer(5)]],
    device const float* rgb_forward [[buffer(6)]],
    constant DirectParams& p [[buffer(7)]],
    constant SpatialParams& spatial [[buffer(8)]]
#ifdef FILMVIZ_SPLIT_CACHE
    , device const FILMVIZ_SPLIT_TABLE* split_negative_table [[buffer(9)]]
    , constant SplitCacheParams& split [[buffer(10)]]
#endif
    ,
    uint2 gid [[thread_position_in_grid]])
{
    if(gid.x>=spatial.width||gid.y>=spatial.height) return;
    int x=p.source_x1+int(gid.x), y=p.source_y1+int(gid.y);
    float4 src=read_pixel(source,p.source_row_bytes,x,y,p.source_x1,p.source_y1);
    float3 ap0=p.input_profile==1u?src.xyz:filmviz_ocio_input(src).xyz;
#ifdef FILMVIZ_SPLIT_CACHE
    {
        float4 cached=split_negative_exposure(split_negative_table,split,ap0);
        if(cached.w>0.0f) {
            float scale=exp2(p.exposure_stops);
            float3 flash=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
            float3 tabled=(cached.xyz+flash*(p.negative_flash_percent*0.01f))*scale;
            float masked=max(0.0f,dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0)*scale), mask=1.0f;
            if(spatial.threshold>1e-8f) {
                float onset=0.5f*spatial.threshold;
                if(masked<=onset) mask=0.0f;
                else { float t=clamp((masked-onset)/max(spatial.threshold-onset,1e-8f),0.0f,1.0f); mask=t*t*(3.0f-2.0f*t); }
            }
            uint slot=gid.y*spatial.width+gid.x;
            exposure_output[slot]=float4(tabled,src.w);
            highlight_output[slot]=float4(max(tabled,0.0f)*mask,src.w);
            return;
        }
    }
#endif
    float exposure_scale=exp2(p.exposure_stops);
    // Match the normal path: reconstruct unexposed AP0, then scale exposure once.
    float luminance=dot(float3(0.34396645f,0.72816610f,-0.07213255f),ap0);
    float scene_scale=rgb2spec_scene_scale(ap0,luminance);
    float3 reconstruction=ap0/scene_scale;
    float spectrum_scale=max(1.0f,max(max(reconstruction.x,reconstruction.y),reconstruction.z));
    float3 coeff=rgb2spec_fetch(rgb_scale,rgb_data,p.rgb2spec_resolution,reconstruction/spectrum_scale);
    float3 rgb_target=clamp(reconstruction/spectrum_scale,0.0f,1.0f);
    if(!(rgb_target.x==rgb_target.y&&rgb_target.y==rgb_target.z))
        coeff=rgb2spec_optimize(coeff,rgb_target,rgb_forward,p.rgb2spec_forward_count);
    spectrum_scale*=scene_scale;
    float3 exposure=float3(0.0f);
    for(uint i=0;i<p.spectral_count;++i) {
        float4 s=negative_exposure_data[i];
        exposure+=s.yzw*(spectrum_scale*spectrum(coeff,s.x)
            * exp2(p.reserved_response[0]*(s.x-560.0f)/320.0f));
    }
    float3 reference=p.reference_negative_exposure.xyz*(p.middle_gray/0.18f);
    exposure=(exposure+reference*(p.negative_flash_percent*0.01f))*exposure_scale;
    // Exposure carries intensity; luminance only selects the source mask.
    float safe_luminance=max(0.0f,luminance*exposure_scale), weight=1.0f;
    if(spatial.threshold>1e-8f) {
        float onset=0.5f*spatial.threshold;
        if(safe_luminance<=onset) weight=0.0f;
        else { float t=clamp((safe_luminance-onset)/max(spatial.threshold-onset,1e-8f),0.0f,1.0f); weight=t*t*(3.0f-2.0f*t); }
    }
    uint index=gid.y*spatial.width+gid.x;
    exposure_output[index]=float4(exposure,src.w);
    highlight_output[index]=float4(max(exposure,0.0f)*weight,src.w);
}

kernel void filmviz_box_blur(
    device const float4* source [[buffer(0)]], device float4* destination [[buffer(1)]],
    constant SpatialParams& p [[buffer(2)]], uint2 gid [[thread_position_in_grid]])
{
    if(gid.x>=p.width||gid.y>=p.height) return;
    float4 value=float4(0.0f); int radius=int(p.radius);
    for(int tap=-radius;tap<=radius;++tap) {
        uint x=p.horizontal!=0u?uint(clamp(int(gid.x)+tap,0,int(p.width)-1)):gid.x;
        uint y=p.horizontal==0u?uint(clamp(int(gid.y)+tap,0,int(p.height)-1)):gid.y;
        value+=source[y*p.width+x];
    }
    destination[gid.y*p.width+gid.x]=value/float(2*radius+1);
}

kernel void filmviz_combine_halation(
    device float4* exposure [[buffer(0)]], device const float4* highlight [[buffer(1)]],
    device const float4* near_blur [[buffer(2)]], device const float4* far_blur [[buffer(3)]],
    constant SpatialParams& p [[buffer(4)]], uint2 gid [[thread_position_in_grid]])
{
    if(gid.x>=p.width||gid.y>=p.height) return;
    uint index=gid.y*p.width+gid.x;
    float3 blurred=0.72f*near_blur[index].xyz+0.28f*far_blur[index].xyz;
    float3 spread=max(float3(0.0f),blurred-0.95f*highlight[index].xyz);
    float4 result=exposure[index]; result.xyz+=p.strength*p.scatter.xyz*spread; exposure[index]=result;
}

kernel void filmviz_mtf(
    device const float4* source [[buffer(0)]], device float4* destination [[buffer(1)]],
    device const float* weights [[buffer(2)]], constant SpatialParams& p [[buffer(3)]],
    uint2 gid [[thread_position_in_grid]])
{
    if(gid.x>=p.width||gid.y>=p.height) return;
    int radius=int(p.radius); float3 value=float3(0.0f);
    for(int tap=-radius;tap<=radius;++tap) {
        uint x=p.horizontal!=0u?uint(clamp(int(gid.x)+tap,0,int(p.width)-1)):gid.x;
        uint y=p.horizontal==0u?uint(clamp(int(gid.y)+tap,0,int(p.height)-1)):gid.y;
        float3 sample=source[y*p.width+x].xyz;
        if(p.gamma24!=0u&&p.horizontal!=0u) sample=pow(max(sample,0.0f),float3(2.4f));
        uint w=uint(tap+radius);
        value+=sample*float3(weights[w],weights[uint(2*radius+1)+w],weights[uint(4*radius+2)+w]);
    }
    if(p.gamma24!=0u&&p.horizontal==0u) value=pow(max(value,0.0f),float3(1.0f/2.4f));
    if(p.horizontal==0u&&p.reserved0==0u) value=clamp(value,0.0f,1.0f);
    destination[gid.y*p.width+gid.x]=float4(value,source[gid.y*p.width+gid.x].w);
}

kernel void filmviz_copy_dense(
    device const float4* source [[buffer(0)]], device uchar* destination [[buffer(1)]],
    constant DirectParams& p [[buffer(2)]],
    device const float4* negative_residual [[buffer(3)]],
    device const float4* print_residual [[buffer(4)]], uint2 gid [[thread_position_in_grid]])
{
    uint width=uint(p.render_x2-p.render_x1),height=uint(p.render_y2-p.render_y1);
    if(gid.x>=width||gid.y>=height) return;
    int x=p.render_x1+int(gid.x),y=p.render_y1+int(gid.y);
    uint index=gid.y*width+gid.x;
    float4 pixel=source[index];
    if(FILMVIZ_GRAIN(p)) {
        float3 base=p.output_profile==1?pow(max(pixel.xyz,0.0f),float3(2.4f)):pixel.xyz;
        float3 relative=(negative_residual[index].xyz+print_residual[index].xyz)/max(base,1e-6f);
        float neutral=dot(float3(0.2126f,0.7152f,0.0722f),relative);
        if(p.grain_chroma!=1.0f) {
            float3 luma=p.output_profile==1?float3(0.2126f,0.7152f,0.0722f)
                :float3(0.34396645f,0.72816610f,-0.07213255f);
            float3 contributions=luma*base;
            float luminance=dot(contributions,float3(1.0f));
            // Preserve the absolute luminance noise of the full-chroma composite.
            if(luminance>1e-6f) {
                relative=neutral+1.0f*(relative-neutral);
                neutral=dot(contributions,relative)/luminance;
            }
        }
        relative=neutral+p.grain_chroma*(relative-neutral);
        // Match ImageProcessor's empirical, noise-free highlight trim.
        float peak=max(0.0f,max(base.x,max(base.y,base.z)));
        float t=clamp((peak-0.12f)/(0.65f-0.12f),0.0f,1.0f);
        float highlight=t*t*(3.0f-2.0f*t);
        float u=clamp(peak/0.12f,0.0f,1.0f);
        float shadow=1.0f-u*u*(3.0f-2.0f*u);
        float visibility=p.grain_tonal_enabled!=0u
            ?(0.80f-0.45f*highlight)*(shadow*p.grain_shadows
                +(1.0f-shadow-highlight)*p.grain_midtones+highlight*p.grain_highlights):1.0f;
        float3 grained=base*(1.0f+visibility*relative);
        pixel.xyz=p.output_profile==1?pow(max(grained,0.0f),float3(1.0f/2.4f)):grained;
        pixel.xyz=clamp(pixel.xyz,0.0f,1.0f);
    }
    write_pixel(destination,p.destination_row_bytes,x,y,p.destination_x1,p.destination_y1,pixel);
}
)METAL";

id<MTLBuffer>
make_buffer(id<MTLDevice> device, const std::vector<float>& values)
{
    return values.empty() ? nil
                          : [device newBufferWithBytes:values.data()
                                                length:values.size() * sizeof(float)
                                               options:MTLResourceStorageModeShared];
}

MTLSize
threadgroup_size(id<MTLComputePipelineState> pipeline)
{
    const NSUInteger width = std::max<NSUInteger>(1, pipeline.threadExecutionWidth);
    const NSUInteger height
        = std::max<NSUInteger>(1, std::min<NSUInteger>(pipeline.maxTotalThreadsPerThreadgroup / width, 4));

    return MTLSizeMake(width, height, 1);
}

bool
encode_2d(id<MTLCommandBuffer> command, id<MTLComputePipelineState> pipeline, NSUInteger width, NSUInteger height,
          const std::function<void(id<MTLComputeCommandEncoder>)>& bind)
{
    id<MTLComputeCommandEncoder> encoder = [command computeCommandEncoder];

    if (!encoder)
        return false;

    [encoder setComputePipelineState:pipeline];
    bind(encoder);
    [encoder dispatchThreads:MTLSizeMake(width, height, 1) threadsPerThreadgroup:threadgroup_size(pipeline)];
    [encoder endEncoding];
    return true;
}

using SplitCacheParams = FilmvizSplitCacheParams;

struct DirectResources {
    id<MTLBuffer> negative_exposure = nil;
    id<MTLBuffer> negative_density = nil;
    id<MTLBuffer> status_m = nil;
    id<MTLBuffer> print_exposure = nil;
    id<MTLBuffer> print_density = nil;
    id<MTLBuffer> viewer = nil;
    id<MTLBuffer> curves = nil;
    id<MTLBuffer> rgb_scale = nil;
    id<MTLBuffer> rgb_data = nil;
    id<MTLBuffer> rgb_forward = nil;
    id<MTLBuffer> negative_granularity = nil;
    id<MTLBuffer> print_granularity = nil;
    FilmDirectData data;
};

std::mutex gDirectCacheMutex;
std::unordered_map<std::string, std::weak_ptr<DirectResources>> gDirectCache;

struct RenderCompletion {
    std::mutex mutex;
    std::condition_variable ready;
    bool done = false;
    bool failed = false;
};

void
log_metal_memory(const char* event, id<MTLDevice> device, std::size_t temporary_bytes = 0,
                 std::size_t reusable_bytes = 0)
{
    if (!FilmvizOfxLog::memory_enabled())
        return;

    std::ostringstream details;

    details << "metal_device_bytes=" << device.currentAllocatedSize << " plugin_temporary_bytes=" << temporary_bytes
            << " plugin_reusable_input_bytes=" << reusable_bytes;
    // currentAllocatedSize includes other users of this host-owned device;
    // plugin_temporary_bytes counts working-buffer capacity used by this pass,
    // including allocations retained for reuse by later renders.
    FilmvizOfxLog::memory(event, details.str());
}

}  // namespace

struct FilmvizDirectMetalProcessor::Impl {
    unsigned diagnostic_stage = 0;
    const NegativeProfileCatalog::Profile* negative_profile = nullptr;
    const PrintProfileCatalog::Profile* print_profile = nullptr;
    std::unique_ptr<InputTransform> input_transform;
    std::string input_key;
    std::string ocio_shader;
    std::string compiled_input_key;
    bool gpu_input = false;
    bool last_input_gpu = false;
    std::string variant_key;
    std::unordered_map<std::string, id<MTLComputePipelineState>> variants;
    std::unique_ptr<OutputTransform> output_transform;
    std::string output_key;
    id<MTLDevice> device = nil;
    id<MTLLibrary> library = nil;
    id<MTLComputePipelineState> pipeline = nil;
    id<MTLComputePipelineState> diagnostic_pipeline = nil;
    id<MTLComputePipelineState> prepare_exposure = nil;
    id<MTLComputePipelineState> prepare_halation = nil;
    id<MTLComputePipelineState> box_blur = nil;
    id<MTLComputePipelineState> combine_halation = nil;
    id<MTLComputePipelineState> mtf = nil;
    id<MTLComputePipelineState> copy_dense = nil;
    id<MTLBuffer> negative_exposure = nil;
    id<MTLBuffer> negative_density = nil;
    id<MTLBuffer> status_m = nil;
    id<MTLBuffer> print_exposure = nil;
    id<MTLBuffer> print_density = nil;
    id<MTLBuffer> viewer = nil;
    id<MTLBuffer> curves = nil;
    id<MTLBuffer> rgb_scale = nil;
    id<MTLBuffer> rgb_data = nil;
    id<MTLBuffer> rgb_forward = nil;
    id<MTLBuffer> negative_granularity = nil;
    id<MTLBuffer> print_granularity = nil;
    id<MTLBuffer> converted = nil;
    id<MTLBuffer> halation_prepared = nil, halation_highlight = nil;
    id<MTLBuffer> halation_near_a = nil, halation_near_b = nil;
    id<MTLBuffer> halation_far_a = nil, halation_far_b = nil;
    id<MTLBuffer> negative_residual = nil, print_residual = nil;
    id<MTLBuffer> dense_a = nil, dense_b = nil;
    id<MTLBuffer> mtf_weights = nil, grain_weights = nil;
    id<MTLBuffer> output_staging = nil;
    LensModel::Workspace lens_workspace;
    std::shared_ptr<RenderCompletion> last_render_completion;
    FilmDirectData data;
    SpatialResponseModel spatial_response;
    bool spatial_response_valid = false;
    std::string spatial_profile_key;
    std::string profile_key;
    std::shared_ptr<DirectResources> shared_resources;
    // Split cache (fast_playback): a second library compiled from the same source with
    // FILMVIZ_SPLIT_CACHE defined, so the exact library is never affected.
    std::string shader_source;
    id<MTLLibrary> split_library = nil;
    bool split_library_failed = false;
    bool split_ready = false;
    id<MTLComputePipelineState> split_pipeline = nil;
    id<MTLComputePipelineState> split_prepare_exposure = nil;
    id<MTLComputePipelineState> split_exposure_fallback = nil;
    id<MTLComputePipelineState> split_prepare_halation = nil;
    id<MTLComputePipelineState> split_build_negative = nil;
    id<MTLComputePipelineState> split_build_calibration = nil;
    id<MTLComputePipelineState> split_build_print = nil;
    id<MTLBuffer> split_negative_table = nil;
    id<MTLBuffer> split_fallback_count = nil, split_fallback_pixels = nil;
    id<MTLBuffer> split_calibration_table = nil;
    id<MTLBuffer> split_print_table = nil;
    // Per-cell coordinate and running flag of the resumable print solve during a table build.
    id<MTLBuffer> split_print_state = nil;
    std::string split_negative_key, split_calibration_key, split_print_key;
    // Set from a table-build slab's completion handler when the GPU rejected it; the next render
    // then rebuilds every table instead of sampling a partially written one.
    std::shared_ptr<std::atomic<bool>> split_build_failed = std::make_shared<std::atomic<bool>>(false);
    SplitCacheParams split_params;
};

FilmvizDirectMetalProcessor::FilmvizDirectMetalProcessor()
    : impl_(std::make_unique<Impl>())
{}

FilmvizDirectMetalProcessor::~FilmvizDirectMetalProcessor() = default;
bool
FilmvizDirectMetalProcessor::uses_gpu_input() const
{
    return impl_->last_input_gpu;
}

void
FilmvizDirectMetalProcessor::set_diagnostic_stage(unsigned stage)
{
    impl_->diagnostic_stage = stage <= 6 ? stage : 0;
}

std::size_t
FilmvizDirectMetalProcessor::device_allocated_bytes(void* command_queue)
{
    if (!command_queue)
        return 0;

    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)command_queue;

    return static_cast<std::size_t>(queue.device.currentAllocatedSize);
}

void
FilmvizDirectMetalProcessor::invalidate_profiles()
{
    impl_->negative_exposure = nil;
    impl_->negative_density = nil;
    impl_->status_m = nil;
    impl_->print_exposure = nil;
    impl_->print_density = nil;
    impl_->viewer = nil;
    impl_->curves = nil;
    impl_->rgb_scale = nil;
    impl_->rgb_data = nil;
    impl_->rgb_forward = nil;
    impl_->negative_granularity = nil;
    impl_->print_granularity = nil;
    impl_->shared_resources.reset();
    impl_->profile_key.clear();
    impl_->spatial_response_valid = false;
    impl_->spatial_profile_key.clear();
}

bool
FilmvizDirectMetalProcessor::configure(const FilmvizOfxRenderSettings& requested, const std::string& resources_directory,
                                       void* command_queue, std::string& error)
{
    // Host worker threads may retain their autorelease pool across many renders.
    @autoreleasepool {
        error.clear();
        auto settings = requested;
        const int adx_bits = OutputTransform::negative_adx_bits(
            static_cast<OutputTransform::Encoding>(settings.output_profile), resources_directory);
        if (adx_bits) {
            settings.print_profile = "none";
            settings.grain_enabled = false;
            settings.negative_mtf_amount = settings.print_mtf_amount = 0.0f;
            settings.halation_enabled = false;
        }
        if (!LensModel::valid(settings.lens)) {
            error = "invalid lens settings";
            return false;
        }
        if (!std::isfinite(settings.grain_size) || settings.grain_size <= 0.0f
            || !std::isfinite(settings.image_width_mm) || settings.image_width_mm <= 0.0f
            || !std::isfinite(settings.negative_grain) || settings.negative_grain < 0.0f
            || !std::isfinite(settings.print_grain) || settings.print_grain < 0.0f
            || !std::isfinite(settings.grain_chroma) || settings.grain_chroma < 0.0f) {
            error = "Invalid grain settings";
            return false;
        }
        if (!FilmColorResponse::valid_tuning(settings.color_response)) {
            error = "Invalid color response tuning";
            return false;
        }
        try {
            impl_->negative_profile = NegativeProfileCatalog::find(settings.negative_profile, resources_directory);
            impl_->print_profile = settings.print_profile == "none"
                                       ? nullptr
                                       : PrintProfileCatalog::find(settings.print_profile, resources_directory);
            if (!impl_->negative_profile || !impl_->negative_profile->renderable
                || (settings.print_profile != "none" && (!impl_->print_profile || !impl_->print_profile->renderable))) {
                error = "Selected profile cannot be rendered; inspect the native inventory for details";
                return false;
            }
            if (impl_->negative_profile->reversal
                && (settings.print_profile != "none" || settings.push_pull_stops != 0
                    || settings.negative_bleach_bypass != 0)) {
                error = "Reversal requires no print and does not use negative push/pull or bleach models";
                return false;
            }
            if ((settings.negative_mtf_amount > 0 && !impl_->negative_profile->mtf_available)
                || (settings.print_mtf_amount > 0 && impl_->print_profile && !impl_->print_profile->mtf_available)) {
                error = "MTF is not measured for the selected stock; CTF is not substituted";
                return false;
            }
            if (settings.grain_enabled
                && ((settings.negative_grain > 0 && !impl_->negative_profile->grain_available)
                    || (settings.print_grain > 0 && impl_->print_profile && !impl_->print_profile->grain_available))) {
                error = "Requested grain has no assigned native measurements; disable that grain stage";
                return false;
            }
            const std::string output_key = resources_directory + ':' + std::to_string(settings.output_profile);
            if (!impl_->output_transform || impl_->output_key != output_key) {
                impl_->output_transform
                    = std::make_unique<OutputTransform>(static_cast<OutputTransform::Encoding>(settings.output_profile),
                                                        resources_directory);
                impl_->output_key = output_key;
            }
            const std::string input_key = resources_directory + ':' + std::to_string(settings.input_profile);
            if (!impl_->input_transform || impl_->input_key != input_key) {
                impl_->input_transform
                    = std::make_unique<InputTransform>(static_cast<InputTransform::Encoding>(settings.input_profile),
                                                       resources_directory);
                impl_->input_key = input_key;
                impl_->ocio_shader.clear();
                // Compile OCIO's analytical transform, never a sampled substitute.
                namespace OCIO = OCIO_NAMESPACE;
                const auto& catalog = FilmvizOCIO::catalog(resources_directory);
                auto shader = OCIO::GpuShaderDesc::CreateShaderDesc();
                shader->setLanguage(OCIO::GPU_LANGUAGE_MSL_2_0);
                shader->setFunctionName("filmviz_ocio_input");
                try {
                    auto gpu = catalog.config
                                   ->getProcessor(catalog.names.at(settings.input_profile).c_str(), "ACES2065-1")
                                   ->getDefaultGPUProcessor();
                    gpu->extractGpuShaderInfo(shader);
                    const auto& name = catalog.names.at(settings.input_profile);
                    // Promote input encodings independently at the strict OCIO
                    // agreement gate. Unverified encodings retain full CPU OCIO.
                    const bool verified = name == "ARRI LogC3 (EI800)" || name == "ACES2065-1"
                                          || name == "S-Log3 S-Gamut3.Cine" || name == "ACEScg";
                    if (verified && shader->getNumTextures() == 0 && shader->getNum3DTextures() == 0
                        && shader->getNumUniforms() == 0)
                        impl_->ocio_shader = shader->getShaderText();
                } catch (const std::exception&) {}
            }
        } catch (const std::exception& exception) {
            error = std::string("OCIO colour transform: ") + exception.what();
            return false;
        }

        if (!command_queue) {
            error = "Resolve did not provide a Metal command queue";
            return false;
        }
        id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)command_queue;
        id<MTLDevice> device = queue.device;
        if (!device) {
            error = "Resolve Metal command queue has no device";
            return false;
        }
        if (impl_->device != device || !impl_->library || impl_->compiled_input_key != impl_->input_key) {
            impl_->device = device;
            impl_->profile_key.clear();
            impl_->converted = nil;
            impl_->last_render_completion.reset();
            impl_->halation_prepared = nil;
            impl_->halation_highlight = nil;
            impl_->halation_near_a = nil;
            impl_->halation_near_b = nil;
            impl_->halation_far_a = nil;
            impl_->halation_far_b = nil;
            impl_->negative_residual = nil;
            impl_->print_residual = nil;
            impl_->dense_a = nil;
            impl_->dense_b = nil;
            impl_->mtf_weights = nil;
            impl_->grain_weights = nil;
            impl_->output_staging = nil;
            impl_->split_fallback_count = nil;
            impl_->split_fallback_pixels = nil;
            NSError* library_error = nil;
            MTLCompileOptions* options = [[MTLCompileOptions alloc] init];
            std::string shader_source = kDirectMetalSource;
            impl_->gpu_input = !impl_->ocio_shader.empty();
            if (impl_->gpu_input) {
                const std::string marker = "using namespace metal;";
                shader_source.insert(shader_source.find(marker) + marker.size(),
                                     "\n#define FILMVIZ_OCIO_INPUT 1\n" + impl_->ocio_shader);
            }
            impl_->library = [device newLibraryWithSource:[NSString stringWithUTF8String:shader_source.c_str()]
                                                  options:options
                                                    error:&library_error];
            if (!impl_->library && impl_->gpu_input) {
                impl_->gpu_input = false;
                impl_->library = [device newLibraryWithSource:[NSString stringWithUTF8String:kDirectMetalSource]
                                                      options:options
                                                        error:&library_error];
            }
            impl_->shader_source = impl_->gpu_input ? shader_source : std::string(kDirectMetalSource);
            impl_->split_library = nil;
            impl_->split_library_failed = false;
            impl_->split_negative_key.clear();
            impl_->compiled_input_key = impl_->input_key;
            impl_->variants.clear();
            impl_->variant_key.clear();
            if (!impl_->library) {
                error = library_error ? [[library_error localizedDescription] UTF8String]
                                      : "could not compile direct Filmviz Metal library";
                return false;
            }
            NSError* pipeline_error = nil;
            auto make_pipeline = [&](NSString* name) -> id<MTLComputePipelineState> {
                id<MTLFunction> function = [impl_->library newFunctionWithName:name];

                return function ? [device newComputePipelineStateWithFunction:function error:&pipeline_error] : nil;
            };

            impl_->prepare_halation = make_pipeline(@"filmviz_prepare_halation");
            impl_->prepare_exposure = make_pipeline(@"filmviz_prepare_exposure");
            impl_->box_blur = make_pipeline(@"filmviz_box_blur");
            impl_->combine_halation = make_pipeline(@"filmviz_combine_halation");
            impl_->mtf = make_pipeline(@"filmviz_mtf");

            if (!impl_->prepare_exposure || !impl_->prepare_halation || !impl_->box_blur || !impl_->combine_halation
                || !impl_->mtf) {
                error = pipeline_error ? [[pipeline_error localizedDescription] UTF8String]
                                       : "could not create Filmviz Metal pipelines";
                return false;
            }
        }
        const unsigned grain_mask = settings.grain_enabled ? (settings.negative_grain > 0.0f ? 1u : 0u)
                                                                 | (settings.print_grain > 0.0f ? 2u : 0u)
                                                           : 0u;
        const unsigned negative_route = impl_->negative_profile->monochrome
                                            ? (impl_->negative_profile->reversal ? 2u : 1u)
                                            : 0u;
        const unsigned print_route = adx_bits ? (adx_bits == 10 ? 5u : 4u) : settings.print_profile != "none"
                                         ? (impl_->print_profile->monochrome ? 1u : 0u)
                                         : (negative_route == 0 ? (impl_->negative_profile->reversal ? 3u : 2u) : 0u);
        const std::string variant = std::to_string(grain_mask) + ':' + std::to_string(negative_route) + ':'
                                    + std::to_string(print_route);
        if (variant != impl_->variant_key) {
            MTLFunctionConstantValues* values = [[MTLFunctionConstantValues alloc] init];
            [values setConstantValue:&grain_mask type:MTLDataTypeUInt atIndex:0];
            [values setConstantValue:&negative_route type:MTLDataTypeUInt atIndex:1];
            [values setConstantValue:&print_route type:MTLDataTypeUInt atIndex:2];
            auto specialize = [&](NSString* name, bool prepared) -> id<MTLComputePipelineState> {
                [values setConstantValue:&prepared type:MTLDataTypeBool atIndex:3];
                const std::string key = variant + name.UTF8String + (prepared ? ":prepared" : ":direct");
                const auto found = impl_->variants.find(key);
                if (found != impl_->variants.end())
                    return found->second;
                NSError* failure = nil;
                id<MTLFunction> function = [impl_->library newFunctionWithName:name
                                                                constantValues:values
                                                                         error:&failure];
                id<MTLComputePipelineState> pipeline = function ? [device newComputePipelineStateWithFunction:function
                                                                                                        error:&failure]
                                                                : nil;
                if (!pipeline) {
                    error = failure ? failure.localizedDescription.UTF8String : "could not specialize Filmviz kernel";
                    return nil;
                }
                impl_->variants.emplace(key, pipeline);
                return pipeline;
            };
            impl_->pipeline = specialize(@"filmviz_direct", true);
            impl_->diagnostic_pipeline = specialize(@"filmviz_direct", false);
            impl_->copy_dense = specialize(@"filmviz_copy_dense", true);
            if (!impl_->pipeline || !impl_->diagnostic_pipeline || !impl_->copy_dense)
                return false;
            impl_->variant_key = variant;
        }
        impl_->split_ready = false;
        if (settings.fast_playback && impl_->diagnostic_stage == 0) {
            if (!impl_->split_library && !impl_->split_library_failed) {
                std::string split_source = impl_->shader_source;
                const std::string marker = "using namespace metal;";
                split_source.insert(split_source.find(marker) + marker.size(), "\n#define FILMVIZ_SPLIT_CACHE 1\n");
                NSError* split_error = nil;
                impl_->split_library = [device newLibraryWithSource:[NSString stringWithUTF8String:split_source.c_str()]
                                                            options:[[MTLCompileOptions alloc] init]
                                                              error:&split_error];
                if (!impl_->split_library) {
                    impl_->split_library_failed = true;
                    FilmvizOfxLog::write("fast_playback_unavailable",
                                         split_error ? split_error.localizedDescription.UTF8String : "compile failed");
                }
                impl_->split_build_negative = nil;
                impl_->split_build_calibration = nil;
                impl_->split_build_print = nil;
            }
            if (impl_->split_library) {
                MTLFunctionConstantValues* values = [[MTLFunctionConstantValues alloc] init];
                [values setConstantValue:&grain_mask type:MTLDataTypeUInt atIndex:0];
                [values setConstantValue:&negative_route type:MTLDataTypeUInt atIndex:1];
                [values setConstantValue:&print_route type:MTLDataTypeUInt atIndex:2];
                const bool prepared = true;
                [values setConstantValue:&prepared type:MTLDataTypeBool atIndex:3];
                const auto split_pipeline = [&](NSString* name, bool constants) -> id<MTLComputePipelineState> {
                    const std::string key = std::string("split:") + (constants ? variant : std::string()) + ':'
                                            + name.UTF8String;
                    const auto found = impl_->variants.find(key);
                    if (found != impl_->variants.end())
                        return found->second;
                    NSError* failure = nil;
                    id<MTLFunction> function = constants ? [impl_->split_library newFunctionWithName:name
                                                                                      constantValues:values
                                                                                               error:&failure]
                                                         : [impl_->split_library newFunctionWithName:name];
                    id<MTLComputePipelineState> pipeline
                        = function ? [device newComputePipelineStateWithFunction:function error:&failure] : nil;
                    if (pipeline)
                        impl_->variants.emplace(key, pipeline);
                    else
                        FilmvizOfxLog::write("fast_playback_unavailable",
                                             failure ? failure.localizedDescription.UTF8String : name.UTF8String);
                    return pipeline;
                };
                impl_->split_pipeline = split_pipeline(@"filmviz_direct", true);
                impl_->split_prepare_exposure = split_pipeline(@"filmviz_prepare_exposure", false);
                impl_->split_exposure_fallback = split_pipeline(@"filmviz_prepare_exposure_fallback", false);
                impl_->split_prepare_halation = split_pipeline(@"filmviz_prepare_halation", false);
                impl_->split_build_negative = split_pipeline(@"filmviz_split_build_negative", false);
                impl_->split_build_calibration = split_pipeline(@"filmviz_split_build_calibration", false);
                impl_->split_build_print = split_pipeline(@"filmviz_split_build_print", false);
                impl_->split_ready = impl_->split_pipeline && impl_->split_prepare_exposure
                                     && impl_->split_exposure_fallback && impl_->split_prepare_halation
                                     && impl_->split_build_negative
                                     && impl_->split_build_calibration && impl_->split_build_print;
            }
        }
        const auto fingerprint = RuntimeProfiles::fingerprint(resources_directory, settings.negative_profile,
                                                              settings.print_profile);
        if (fingerprint.empty()) {
            error = "native profile catalog/package missing or invalid";
            return false;
        }
        const std::string profile_key = resources_directory + '\n' + settings.negative_profile + '\n'
                                        + settings.print_profile + '\n' + fingerprint + (adx_bits ? "\nadx" : "");
        if (profile_key != impl_->spatial_profile_key) {
            impl_->spatial_response_valid
                = RuntimeProfiles::spatial_response(resources_directory, settings.negative_profile,
                                                    settings.print_profile, impl_->spatial_response);
            impl_->spatial_profile_key = profile_key;
        }
        const std::string key = std::to_string(reinterpret_cast<std::uintptr_t>((__bridge void*)device)) + '\n'
                                + profile_key;
        if (key == impl_->profile_key && impl_->rgb_data) {
            log_metal_memory("memory_metal_profile_reused", device);
            return true;
        }

        {
            const std::lock_guard<std::mutex> lock(gDirectCacheMutex);
            const auto found = gDirectCache.find(key);
            if (found != gDirectCache.end()) {
                auto shared = found->second.lock();
                if (shared) {
                    impl_->shared_resources = shared;
                    impl_->data = shared->data;
                    impl_->negative_exposure = shared->negative_exposure;
                    impl_->negative_density = shared->negative_density;
                    impl_->status_m = shared->status_m;
                    impl_->print_exposure = shared->print_exposure;
                    impl_->print_density = shared->print_density;
                    impl_->viewer = shared->viewer;
                    impl_->curves = shared->curves;
                    impl_->rgb_scale = shared->rgb_scale;
                    impl_->rgb_data = shared->rgb_data;
                    impl_->rgb_forward = shared->rgb_forward;
                    impl_->negative_granularity = shared->negative_granularity;
                    impl_->print_granularity = shared->print_granularity;
                    impl_->profile_key = key;
                    log_metal_memory("memory_metal_profile_shared", device);
                    return true;
                }
            }
        }

        FilmPipeline pipeline;
        FilmPipeline::Settings baseline;
        baseline.resources_directory = resources_directory;
        baseline.negative_profile = settings.negative_profile;
        baseline.print_profile = settings.print_profile;
        baseline.negative_adx_bits = adx_bits;
        baseline.middle_gray = 0.18f;
        baseline.printer_temperature_kelvin = 3200.0f;
        if (!pipeline.initialize(baseline) || !pipeline.direct_data(impl_->data)) {
            error = pipeline.error().empty() ? "could not export Filmviz direct profile data" : pipeline.error();
            return false;
        }
        impl_->negative_exposure = make_buffer(device, impl_->data.negative_exposure_samples);
        impl_->negative_density = make_buffer(device, impl_->data.negative_density_samples);
        impl_->status_m = make_buffer(device, impl_->data.status_m_samples);
        impl_->print_exposure = make_buffer(device, impl_->data.print_exposure_samples);
        impl_->print_density = make_buffer(device, impl_->data.print_density_samples);
        impl_->viewer = make_buffer(device, impl_->data.viewer_ap0_samples);
        impl_->curves = make_buffer(device, impl_->data.characteristic_points);
        impl_->rgb_scale = make_buffer(device, impl_->data.rgb2spec_scale);
        impl_->rgb_data = make_buffer(device, impl_->data.rgb2spec_data);
        // Upload the identical FP32 forward samples as aligned wavelength/R/G/B
        // records. The trailing matrix and whitepoint keep their original offsets.
        std::vector<float> forward = impl_->data.rgb2spec_forward;
        const auto count = impl_->data.rgb2spec_forward_count;
        for (std::uint32_t i = 0; i < count; ++i)
            for (std::uint32_t channel = 0; channel < 4; ++channel)
                forward[4 * i + channel] = impl_->data.rgb2spec_forward[channel * count + i];
        impl_->rgb_forward = make_buffer(device, forward);
        impl_->negative_granularity = make_buffer(device, impl_->data.negative_granularity_samples);
        impl_->print_granularity = make_buffer(device, impl_->data.print_granularity_samples);
        if (!impl_->negative_exposure || !impl_->negative_density || !impl_->status_m || !impl_->print_exposure
            || !impl_->print_density || !impl_->viewer || !impl_->curves || !impl_->rgb_scale || !impl_->rgb_data
            || !impl_->rgb_forward || !impl_->negative_granularity || !impl_->print_granularity) {
            error = "could not upload Filmviz direct Metal resources";
            return false;
        }
        auto shared = std::make_shared<DirectResources>();
        shared->negative_exposure = impl_->negative_exposure;
        shared->negative_density = impl_->negative_density;
        shared->status_m = impl_->status_m;
        shared->print_exposure = impl_->print_exposure;
        shared->print_density = impl_->print_density;
        shared->viewer = impl_->viewer;
        shared->curves = impl_->curves;
        shared->rgb_scale = impl_->rgb_scale;
        shared->rgb_data = impl_->rgb_data;
        shared->rgb_forward = impl_->rgb_forward;
        shared->negative_granularity = impl_->negative_granularity;
        shared->print_granularity = impl_->print_granularity;
        shared->data = impl_->data;
        impl_->shared_resources = shared;
        {
            const std::lock_guard<std::mutex> lock(gDirectCacheMutex);
            gDirectCache[key] = shared;
        }
        impl_->profile_key = key;
        log_metal_memory("memory_metal_profile_uploaded", device);
        return true;
    }  // @autoreleasepool
}

bool
FilmvizDirectMetalProcessor::render(const FilmvizOfxRenderSettings& requested, void* command_queue,
                                    const FilmvizOfxMetalFrame& source, const FilmvizOfxMetalFrame& destination,
                                    int render_x1, int render_y1, int render_x2, int render_y2, double time,
                                    std::string& error)
{
    // Host worker threads may retain their autorelease pool across many renders.
    @autoreleasepool {
        error.clear();
        auto settings = requested;
        const int adx_bits = impl_->output_transform ? impl_->output_transform->negative_adx_bits() : 0;
        if (adx_bits) {
            settings.print_profile = "none";
            settings.grain_enabled = false;
            settings.negative_mtf_amount = settings.print_mtf_amount = 0.0f;
            settings.halation_enabled = false;
        }
        if (!command_queue || !source.buffer || !destination.buffer || !impl_->pipeline || !impl_->rgb_data) {
            error = "Filmviz direct Metal processor is not configured";
            return false;
        }
        render_x1 = std::max(render_x1, destination.x1);
        render_y1 = std::max(render_y1, destination.y1);
        render_x2 = std::min(render_x2, destination.x2);
        render_y2 = std::min(render_y2, destination.y2);
        if (render_x1 >= render_x2 || render_y1 >= render_y2)
            return true;
        const std::int64_t source_width_value = static_cast<std::int64_t>(source.x2) - source.x1;
        const std::int64_t source_height_value = static_cast<std::int64_t>(source.y2) - source.y1;
        const std::int64_t render_width_value = static_cast<std::int64_t>(render_x2) - render_x1;
        const std::int64_t render_height_value = static_cast<std::int64_t>(render_y2) - render_y1;
        const auto uint32_max = std::numeric_limits<std::uint32_t>::max();
        const auto int_max = std::numeric_limits<int>::max();
        if (source.row_bytes <= 0 || destination.row_bytes <= 0
            || static_cast<std::uint64_t>(source.row_bytes) > uint32_max
            || static_cast<std::uint64_t>(destination.row_bytes) > uint32_max || source_width_value <= 0
            || source_width_value > int_max || source_height_value <= 0 || source_height_value > uint32_max
            || render_width_value <= 0 || render_width_value > int_max || render_height_value <= 0
            || render_height_value > uint32_max) {
            error = "Filmviz Metal frame dimensions exceed the GPU parameter layout";
            return false;
        }
        const std::uint32_t source_width = static_cast<std::uint32_t>(source_width_value);
        const std::uint32_t source_height = static_cast<std::uint32_t>(source_height_value);
        const std::uint32_t render_width = static_cast<std::uint32_t>(render_width_value);
        const std::uint32_t render_height = static_cast<std::uint32_t>(render_height_value);
        const std::size_t granularity_count = impl_->data.negative_granularity_samples.size() / 4u;
        if (granularity_count > uint32_max) {
            error = "Filmviz granularity table exceeds the GPU parameter layout";
            return false;
        }
        FilmvizDirectParams p;
        p.reserved_header[1] = impl_->negative_profile->monochrome ? (impl_->negative_profile->reversal ? 2u : 1u) : 0u;
        p.reserved_header[2] = settings.print_profile != "none" && impl_->print_profile->monochrome ? 1u : 0u;
        if (p.reserved_header[1] == 0u && settings.print_profile == "none")
            p.reserved_header[2] = impl_->negative_profile->reversal ? 3u : 2u;
        if (adx_bits)
            p.reserved_header[2] = adx_bits == 10 ? 5u : 4u;
        p.spectral_count = impl_->data.spectral_count;
        p.rgb2spec_resolution = impl_->data.rgb2spec_resolution;
        p.rgb2spec_forward_count = impl_->data.rgb2spec_forward_count;
        p.input_profile = 1;
        p.output_profile = settings.output_profile;
        p.source_x1 = source.x1;
        p.source_y1 = source.y1;
        p.source_x2 = source.x2;
        p.source_y2 = source.y2;
        p.destination_x1 = destination.x1;
        p.destination_y1 = destination.y1;
        p.destination_x2 = destination.x2;
        p.destination_y2 = destination.y2;
        p.render_x1 = render_x1;
        p.render_y1 = render_y1;
        p.render_x2 = render_x2;
        p.render_y2 = render_y2;
        p.source_row_bytes = static_cast<std::uint32_t>(source.row_bytes);
        p.destination_row_bytes = static_cast<std::uint32_t>(destination.row_bytes);
        p.exposure_stops = settings.exposure_stops;
        p.negative_flash_percent = settings.negative_flash_percent;
        p.print_flash_percent = settings.print_flash_percent;
        p.push_pull_stops = settings.push_pull_stops;
        p.color_density = settings.color_density;
        p.color_depth = settings.color_depth;
        p.response_response_amount = settings.color_response.response_amount;
        p.response_chroma_compression = settings.color_response.chroma_compression;
        p.response_chroma_knee = settings.color_response.chroma_knee;
        p.response_density_center = settings.color_response.density_center;
        p.response_density_width = settings.color_response.density_width;
        p.response_warm_protection = settings.color_response.warm_protection;
        p.response_warm_hue_center = settings.color_response.warm_hue_center;
        p.response_warm_hue_width = settings.color_response.warm_hue_width;
        p.response_warm_hue_shift = settings.color_response.warm_hue_shift;
        p.reserved_response[0] = settings.lens.enabled ? settings.lens.glass_tone : 0.0f;
        p.reserved_response[1] = static_cast<float>(impl_->diagnostic_stage);

        p.negative_bleach_bypass = settings.negative_bleach_bypass;
        p.print_bleach_bypass = settings.print_bleach_bypass;
        p.printer_light_red = settings.printer_light_red;
        p.printer_light_green = settings.printer_light_green;
        p.printer_light_blue = settings.printer_light_blue;
        p.printer_light_master = settings.printer_light_master;
        p.middle_gray = settings.middle_gray;
        p.printer_temperature = settings.printer_temperature;
        p.wavelength_min_nm = impl_->data.wavelength_min_nm;
        p.wavelength_step_nm = impl_->data.wavelength_step_nm;
        p.granularity_count = static_cast<std::uint32_t>(granularity_count);
        p.frame_seed = settings.grain_seed ^ static_cast<std::uint32_t>(std::llround(time * 1000.0));
        p.grain_enabled = settings.grain_enabled ? 1u : 0u;
        p.negative_grain = settings.negative_grain;
        p.print_grain = settings.print_grain;
        p.grain_size = GranularityModel::grain_size_pixels(settings.grain_size, static_cast<int>(source_width),
                                                           settings.image_width_mm);
        p.grain_chroma = settings.grain_chroma;
        const auto grain_texture = GranularityModel::texture(p.grain_size, static_cast<float>(source_width)
                                                                               / settings.image_width_mm);
        p.grain_tonal_enabled = settings.grain_tonal_enabled ? 1u : 0u;
        p.grain_shadows = settings.grain_shadows;
        p.grain_midtones = settings.grain_midtones;
        p.grain_highlights = settings.grain_highlights;
        p.grain_reference_aperture_pixels = grain_texture.aperture_pixels;
        p.negative_zero_stop_log_exposure = impl_->negative_profile->zero_stop_log_exposure;
        p.granularity_density_min = impl_->data.granularity_density_min;
        p.granularity_density_max = impl_->data.granularity_density_max;
        auto copy3 = [](float* dst, const std::array<float, 3>& src) {
            for (int i = 0; i < 3; ++i)
                dst[i] = src[i];
        };
        copy3(p.reference_negative_exposure, impl_->data.reference_negative_exposure);
        copy3(p.reference_negative_density, impl_->data.reference_negative_density);
        copy3(p.minimum_negative_coordinate, impl_->data.minimum_negative_coordinate);
        copy3(p.neutral_negative_increment, impl_->data.neutral_negative_increment);
        p.print_coordinate_count = impl_->data.print_coordinate_count;
        copy3(p.calibration_zero_target, impl_->data.calibration_zero_target);
        copy3(p.calibration_zero_measured, impl_->data.calibration_zero_measured);
        copy3(p.calibration_minimum_status_m, impl_->data.calibration_minimum_status_m);
        copy3(p.print_target_log_exposure, impl_->data.print_target_log_exposure);
        for (int i = 0; i < 3; ++i) {
            p.calibration_jacobian_0[i] = impl_->data.calibration_zero_jacobian[i];
            p.calibration_jacobian_1[i] = impl_->data.calibration_zero_jacobian[3 + i];
            p.calibration_jacobian_2[i] = impl_->data.calibration_zero_jacobian[6 + i];
        }
        const auto& n = impl_->data.negative_characteristic;
        const auto& q = impl_->data.print_characteristic;
        p.curve_negative_01[0] = n[0].offset;
        p.curve_negative_01[1] = n[0].count;
        p.curve_negative_01[2] = n[1].offset;
        p.curve_negative_01[3] = n[1].count;
        p.curve_negative_2_print_0[0] = n[2].offset;
        p.curve_negative_2_print_0[1] = n[2].count;
        p.curve_negative_2_print_0[2] = q[0].offset;
        p.curve_negative_2_print_0[3] = q[0].count;
        p.curve_print_12[0] = q[1].offset;
        p.curve_print_12[1] = q[1].count;
        p.curve_print_12[2] = q[2].offset;
        p.curve_print_12[3] = q[2].count;
        const bool use_halation = settings.halation_enabled && settings.halation_strength > 0.0f
                                  && settings.halation_radius > 0.0f;
        const float print_mtf_amount = settings.print_profile == "none" ? 0.0f : settings.print_mtf_amount;
        const bool use_mtf = settings.negative_mtf_amount > 0.0f || print_mtf_amount > 0.0f;
        const bool use_grain = settings.grain_enabled
                               && (settings.negative_grain > 0.0f || settings.print_grain > 0.0f);
        if (use_mtf && !impl_->spatial_response_valid) {
            error = "Filmviz measured MTF response is unavailable";
            return false;
        }
        id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)command_queue;
        id<MTLDevice> device = queue.device;
        // OCIO evaluates the selected config transform before the spectral GPU pass.
        id<MTLBuffer> input_buffer = (__bridge id<MTLBuffer>)source.buffer;
        // The host may call the next render before the previous GPU submission
        // completes. Wait before writing the shared input buffer again.
        if (impl_->last_render_completion) {
            const auto completion = impl_->last_render_completion;
            std::unique_lock<std::mutex> lock(completion->mutex);
            completion->ready.wait(lock, [&] { return completion->done; });
            const bool failed = completion->failed;
            lock.unlock();
            impl_->last_render_completion.reset();
            if (failed) {
                error = "previous Filmviz Metal render failed";
                return false;
            }
        }
        id<MTLBuffer> converted = input_buffer;
        p.input_profile = 0u;
        impl_->last_input_gpu = impl_->gpu_input && !settings.lens.enabled && !std::getenv("FILMVIZ_OFX_CPU_INPUT");
        if (!impl_->last_input_gpu) {
            p.input_profile = 1u;
            if (!impl_->converted || impl_->converted.length < input_buffer.length) {
                impl_->converted = [device newBufferWithLength:input_buffer.length
                                                       options:MTLResourceStorageModeShared];
            }
            converted = impl_->converted;
            if (!converted) {
                error = "could not allocate OCIO input buffer";
                return false;
            }
            id<MTLCommandBuffer> download = [queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [download blitCommandEncoder];
            [blit copyFromBuffer:input_buffer
                     sourceOffset:0
                         toBuffer:converted
                destinationOffset:0
                             size:input_buffer.length];
            [blit endEncoding];
            [download commit];
            [download waitUntilCompleted];
            if (download.status == MTLCommandBufferStatusError) {
                error = "could not download OCIO input buffer";
                return false;
            }
            try {
                impl_->input_transform->apply_rgba(static_cast<float*>(converted.contents),
                                                   static_cast<int>(source_width), static_cast<int>(source_height),
                                                   source.row_bytes);
                LensModel::apply_rgba(static_cast<float*>(converted.contents), static_cast<int>(source_width),
                                      static_cast<int>(source_height), source.row_bytes, settings.lens,
                                      impl_->lens_workspace);
            } catch (const std::exception& exception) {
                error = exception.what();
                return false;
            }
        }
        id<MTLCommandBuffer> command = [queue commandBuffer];
        const MTLResourceOptions temporary_options = MTLResourceStorageModePrivate;
        // Split cache: (re)build the per-stock tables on the GPU when their inputs change.
        const bool split = !adx_bits && settings.fast_playback && impl_->split_ready && impl_->diagnostic_stage == 0;
        if (split) {
            SplitCacheParams& sp = impl_->split_params;
            if (impl_->split_build_failed->exchange(false)) {
                impl_->split_negative_key.clear();
                impl_->split_calibration_key.clear();
                impl_->split_print_key.clear();
            }
            const auto build_failed = impl_->split_build_failed;
            // Tables are built in slabs of rows (2D) or slices (3D), each committed in its own command
            // buffer ahead of the render, so no single GPU submission runs long enough for macOS to
            // discard it for impacting interactivity. print_info.y carries the slab's first row/slice.
            // A nonzero iteration_chunk also splits each slab of the print coordinate solve into
            // resumable passes of that many iterations (print_info.z/w), with per-cell state kept
            // in impl_->split_print_state between submissions.
            static const bool log_table_timing = std::getenv("FILMVIZ_OFX_TABLE_TIMING") != nullptr;
            // A 2D build (cube false) dispatches width x rows; width 0 means a square size x size table.
            const auto build_slabs = [&](id<MTLComputePipelineState> pipeline, NSUInteger size, NSUInteger width,
                                         bool cube, NSUInteger slab, NSUInteger iteration_chunk,
                                         const std::function<void(id<MTLComputeCommandEncoder>)>& bind) {
                const NSUInteger iterations = iteration_chunk ? kFilmvizSplitPrintIterations : 1;
                const NSUInteger chunk = iteration_chunk ? iteration_chunk : 1;
                for (NSUInteger start = 0; start < size; start += slab)
                for (NSUInteger iteration = 0; iteration < iterations; iteration += chunk) {
                    id<MTLCommandBuffer> slab_command = [queue commandBuffer];
                    id<MTLComputeCommandEncoder> encoder = slab_command ? [slab_command computeCommandEncoder] : nil;
                    if (!encoder)
                        return false;
                    const NSUInteger count = std::min(slab, size - start);
                    sp.print_info[1] = static_cast<std::uint32_t>(start);
                    sp.print_info[2] = iteration_chunk ? static_cast<std::uint32_t>(iteration) : 0u;
                    sp.print_info[3]
                        = iteration_chunk ? static_cast<std::uint32_t>(std::min(iteration + chunk, iterations)) : 0u;
                    [encoder setComputePipelineState:pipeline];
                    bind(encoder);
                    if (cube)
                        [encoder dispatchThreads:MTLSizeMake(size, size, count)
                            threadsPerThreadgroup:MTLSizeMake(8, 8, 4)];
                    else
                        [encoder dispatchThreads:MTLSizeMake(width ? width : size, count, 1)
                            threadsPerThreadgroup:threadgroup_size(pipeline)];
                    [encoder endEncoding];
                    const std::string table = pipeline == impl_->split_build_print         ? "print"
                                              : pipeline == impl_->split_build_calibration ? "calibration"
                                                                                           : "negative";
                    const NSUInteger first = start;
                    const NSUInteger pass = iteration;
                    [slab_command addCompletedHandler:^(id<MTLCommandBuffer> finished) {
                        if (finished.status != MTLCommandBufferStatusError) {
                            if (log_table_timing)
                                FilmvizOfxLog::write("metal_table_timing",
                                                     "table=" + table + " slab_start=" + std::to_string(first)
                                                         + " iteration=" + std::to_string(pass) + " gpu_ms="
                                                         + std::to_string((finished.GPUEndTime - finished.GPUStartTime)
                                                                          * 1000.0));
                            return;
                        }
                        build_failed->store(true);
                        NSError* gpu_error = finished.error;
                        FilmvizOfxLog::write("metal_table_error",
                                             "table=" + table + " slab_start=" + std::to_string(first)
                                                 + " gpu_ms="
                                                 + std::to_string((finished.GPUEndTime - finished.GPUStartTime) * 1000.0)
                                                 + " code=" + std::to_string(gpu_error ? gpu_error.code : 0)
                                                 + " message="
                                                 + (gpu_error ? gpu_error.localizedDescription.UTF8String : "none"));
                    }];
                    [slab_command commit];
                }
                sp.print_info[1] = sp.print_info[2] = sp.print_info[3] = 0;
                return true;
            };
            std::uint32_t glass_bits = 0;
            std::memcpy(&glass_bits, &p.reserved_response[0], sizeof(glass_bits));
            const std::string negative_key = impl_->profile_key + "|glass=" + std::to_string(glass_bits);
            if (negative_key != impl_->split_negative_key) {
                const NSUInteger bytes = NSUInteger(kFilmvizSplitNegativeSize) * kFilmvizSplitNegativeSize * 3u * sizeof(float);
                if (!impl_->split_negative_table || impl_->split_negative_table.length < bytes)
                    impl_->split_negative_table = [device newBufferWithLength:bytes options:temporary_options];
                if (!impl_->split_negative_table) {
                    error = "could not allocate Filmviz split-cache negative table";
                    return false;
                }
                filmviz_split_negative_domain(sp);
                if (!build_slabs(impl_->split_build_negative, kFilmvizSplitNegativeSize, 0, false,
                                 kFilmvizSplitNegativeSlab, 0, [&](id<MTLComputeCommandEncoder> e) {
                                     [e setBuffer:impl_->split_negative_table offset:0 atIndex:0];
                                     [e setBuffer:impl_->negative_exposure offset:0 atIndex:1];
                                     [e setBuffer:impl_->rgb_scale offset:0 atIndex:2];
                                     [e setBuffer:impl_->rgb_data offset:0 atIndex:3];
                                     [e setBuffer:impl_->rgb_forward offset:0 atIndex:4];
                                     [e setBytes:&p length:sizeof(p) atIndex:5];
                                     [e setBytes:&sp length:sizeof(sp) atIndex:6];
                                 })) {
                    error = "could not encode Filmviz split-cache negative table";
                    return false;
                }
                impl_->split_negative_key = negative_key;
            }
            // Density calibration is only used by colour negatives; its cube spans the negative
            // characteristic curves after push/pull contrast about the reference density.
            const bool calibrated = !impl_->negative_profile->monochrome;
            const std::string calibration_key
                = calibrated ? impl_->profile_key + "|push=" + std::to_string(settings.push_pull_stops) : "none";
            if (calibration_key != impl_->split_calibration_key) {
                sp.calibration_size = 0;
                if (calibrated) {
                    filmviz_split_calibration_domain(impl_->data, settings.push_pull_stops, sp);
                    const NSUInteger bytes = NSUInteger(kFilmvizSplitCalibrationSize) * kFilmvizSplitCalibrationSize
                                             * kFilmvizSplitCalibrationSize * 3u * sizeof(float);
                    if (!impl_->split_calibration_table || impl_->split_calibration_table.length < bytes)
                        impl_->split_calibration_table = [device newBufferWithLength:bytes options:temporary_options];
                    if (!impl_->split_calibration_table) {
                        error = "could not allocate Filmviz split-cache calibration table";
                        return false;
                    }
                    if (!build_slabs(impl_->split_build_calibration,
                                     NSUInteger(kFilmvizSplitCalibrationSize) * kFilmvizSplitCalibrationSize,
                                     kFilmvizSplitCalibrationSize, false,
                                     kFilmvizSplitCalibrationSlab, 0, [&](id<MTLComputeCommandEncoder> e) {
                                         [e setBuffer:impl_->split_calibration_table offset:0 atIndex:0];
                                         [e setBuffer:impl_->negative_density offset:0 atIndex:1];
                                         [e setBuffer:impl_->status_m offset:0 atIndex:2];
                                         [e setBytes:&p length:sizeof(p) atIndex:3];
                                         [e setBytes:&sp length:sizeof(sp) atIndex:4];
                                     })) {
                        error = "could not encode Filmviz split-cache calibration table";
                        return false;
                    }
                }
                impl_->split_calibration_key = calibration_key;
            }
            // Status-A print coordinate calibration depends only on the print stock;
            // its cube spans the three print characteristic curves. Reversal stocks reuse the
            // coordinate solve only for grain and keep it exact.
            const bool print_coordinates = impl_->data.print_coordinate_count > 0 && settings.print_profile != "none"
                                           && !impl_->negative_profile->reversal;
            const std::string print_key = print_coordinates ? impl_->profile_key : "none";
            if (print_key != impl_->split_print_key) {
                sp.print_info[0] = 0;
                if (print_coordinates) {
                    filmviz_split_print_domain(impl_->data, sp);
                    const NSUInteger bytes = NSUInteger(kFilmvizSplitPrintSize) * kFilmvizSplitPrintSize * kFilmvizSplitPrintSize * 3u
                                             * sizeof(float);
                    if (!impl_->split_print_table || impl_->split_print_table.length < bytes)
                        impl_->split_print_table = [device newBufferWithLength:bytes options:temporary_options];
                    const NSUInteger state_bytes = NSUInteger(kFilmvizSplitPrintSize) * kFilmvizSplitPrintSize
                                                   * kFilmvizSplitPrintSize * 4u * sizeof(float);
                    if (!impl_->split_print_state || impl_->split_print_state.length < state_bytes)
                        impl_->split_print_state = [device newBufferWithLength:state_bytes options:temporary_options];
                    if (!impl_->split_print_table || !impl_->split_print_state
                        || !build_slabs(impl_->split_build_print, kFilmvizSplitPrintSize, 0, true, kFilmvizSplitPrintSlab,
                                        kFilmvizSplitPrintIterationChunk, [&](id<MTLComputeCommandEncoder> e) {
                                            [e setBuffer:impl_->split_print_table offset:0 atIndex:0];
                                            [e setBuffer:impl_->print_density offset:0 atIndex:1];
                                            [e setBytes:&p length:sizeof(p) atIndex:2];
                                            [e setBytes:&sp length:sizeof(sp) atIndex:3];
                                            [e setBuffer:impl_->split_print_state offset:0 atIndex:4];
                                        })) {
                        error = "could not build Filmviz split-cache print table";
                        return false;
                    }
                }
                impl_->split_print_key = print_key;
            }
        }
        // Tables are always bound for the split-cache pipelines; unused ones are never read.
        id<MTLBuffer> split_calibration = impl_->split_calibration_table ? impl_->split_calibration_table
                                                                         : impl_->split_negative_table;
        id<MTLBuffer> split_print = impl_->split_print_table ? impl_->split_print_table : impl_->split_negative_table;
        const auto scratch = [&](id<MTLBuffer> __strong& buffer, NSUInteger bytes,
                                 MTLResourceOptions options) -> id<MTLBuffer> {
            if (!buffer || buffer.length < bytes)
                buffer = [device newBufferWithLength:bytes options:options];

            return buffer;
        };
        id<MTLBuffer> prepared = converted;
        id<MTLBuffer> highlight = nil, near_a = nil, near_b = nil, far_a = nil, far_b = nil;
        FilmvizDirectSpatialParams spatial;
        if (!use_halation && impl_->diagnostic_stage == 0) {
            const NSUInteger bytes = static_cast<NSUInteger>(source_width) * source_height * sizeof(float) * 4u;
            prepared = scratch(impl_->halation_prepared, bytes, temporary_options);
            if (!prepared) {
                error = "could not allocate exposure buffer";
                return false;
            }
            spatial.width = source_width;
            spatial.height = source_height;
            if (split) {
                const NSUInteger index_bytes = NSUInteger(source_width) * source_height * sizeof(std::uint32_t);
                if (!scratch(impl_->split_fallback_count, sizeof(std::uint32_t), temporary_options)
                    || !scratch(impl_->split_fallback_pixels, index_bytes, temporary_options)) {
                    error = "could not allocate exact exposure work list";
                    return false;
                }
                id<MTLBlitCommandEncoder> reset = [command blitCommandEncoder];
                if (!reset) {
                    error = "could not reset exact exposure work list";
                    return false;
                }
                [reset fillBuffer:impl_->split_fallback_count range:NSMakeRange(0, sizeof(std::uint32_t)) value:0];
                [reset endEncoding];
            }
            const auto bind_exposure = [&](id<MTLComputeCommandEncoder> e) {
                [e setBuffer:prepared offset:0 atIndex:1];
                [e setBuffer:impl_->negative_exposure offset:0 atIndex:3];
                [e setBuffer:impl_->rgb_scale offset:0 atIndex:4];
                [e setBuffer:impl_->rgb_data offset:0 atIndex:5];
                [e setBuffer:impl_->rgb_forward offset:0 atIndex:6];
                [e setBytes:&p length:sizeof(p) atIndex:7];
                [e setBytes:&spatial length:sizeof(spatial) atIndex:8];
                if (split) {
                    [e setBuffer:impl_->split_fallback_count offset:0 atIndex:11];
                    [e setBuffer:impl_->split_fallback_pixels offset:0 atIndex:12];
                }
            };
            if (!encode_2d(command, split ? impl_->split_prepare_exposure : impl_->prepare_exposure, source_width,
                           source_height, [&](id<MTLComputeCommandEncoder> e) {
                               bind_exposure(e);
                               [e setBuffer:converted offset:0 atIndex:0];
                               if (split) {
                                   [e setBuffer:impl_->split_negative_table offset:0 atIndex:9];
                                   [e setBytes:&impl_->split_params length:sizeof(SplitCacheParams) atIndex:10];
                               }
                           })
                || (split && !encode_2d(command, impl_->split_exposure_fallback, source_width, source_height,
                                        bind_exposure))) {
                error = "could not prepare exposure";
                return false;
            }
            p.reserved_header[0] = 2u;
        }
        if (use_halation) {
            const NSUInteger bytes = static_cast<NSUInteger>(source_width) * source_height * sizeof(float) * 4u;
            prepared = scratch(impl_->halation_prepared, bytes, temporary_options);
            highlight = scratch(impl_->halation_highlight, bytes, temporary_options);
            near_a = scratch(impl_->halation_near_a, bytes, temporary_options);
            near_b = scratch(impl_->halation_near_b, bytes, temporary_options);
            far_a = scratch(impl_->halation_far_a, bytes, temporary_options);
            far_b = scratch(impl_->halation_far_b, bytes, temporary_options);
            if (!prepared || !highlight || !near_a || !near_b || !far_a || !far_b) {
                error = "could not allocate Filmviz Metal halation buffers";
                return false;
            }
            spatial.width = source_width;
            spatial.height = source_height;
            spatial.strength = settings.halation_strength;
            spatial.threshold = settings.halation_threshold;
            if (!encode_2d(command, split ? impl_->split_prepare_halation : impl_->prepare_halation, source_width,
                           source_height, [&](id<MTLComputeCommandEncoder> e) {
                               [e setBuffer:converted offset:0 atIndex:0];
                               [e setBuffer:prepared offset:0 atIndex:1];
                               [e setBuffer:highlight offset:0 atIndex:2];
                               [e setBuffer:impl_->negative_exposure offset:0 atIndex:3];
                               [e setBuffer:impl_->rgb_scale offset:0 atIndex:4];
                               [e setBuffer:impl_->rgb_data offset:0 atIndex:5];
                               [e setBuffer:impl_->rgb_forward offset:0 atIndex:6];
                               [e setBytes:&p length:sizeof(p) atIndex:7];
                               [e setBytes:&spatial length:sizeof(spatial) atIndex:8];
                               if (split) {
                                   [e setBuffer:impl_->split_negative_table offset:0 atIndex:9];
                                   [e setBytes:&impl_->split_params length:sizeof(SplitCacheParams) atIndex:10];
                               }
                           })) {
                error = "could not encode Filmviz Metal halation preparation";
                return false;
            }
            auto blur_three = [&](id<MTLBuffer> initial, id<MTLBuffer> a, id<MTLBuffer> b, int radius) {
                spatial.radius = static_cast<std::uint32_t>(radius);

                for (int pass = 0; pass < 3; ++pass) {
                    spatial.horizontal = 1;
                    id<MTLBuffer> input = pass == 0 ? initial : a;

                    if (!encode_2d(command, impl_->box_blur, source_width, source_height,
                                   [&](id<MTLComputeCommandEncoder> e) {
                                       [e setBuffer:input offset:0 atIndex:0];
                                       [e setBuffer:b offset:0 atIndex:1];
                                       [e setBytes:&spatial length:sizeof(spatial) atIndex:2];
                                   }))
                        return false;

                    spatial.horizontal = 0;

                    if (!encode_2d(command, impl_->box_blur, source_width, source_height,
                                   [&](id<MTLComputeCommandEncoder> e) {
                                       [e setBuffer:b offset:0 atIndex:0];
                                       [e setBuffer:a offset:0 atIndex:1];
                                       [e setBytes:&spatial length:sizeof(spatial) atIndex:2];
                                   }))
                        return false;
                }

                return true;
            };
            if (!blur_three(highlight, near_a, near_b, filmviz_halation_box_radius(settings.halation_radius))
                || !blur_three(highlight, far_a, far_b, filmviz_halation_box_radius(settings.halation_radius * 2.2f))) {
                error = "could not encode Filmviz Metal halation blur";
                return false;
            }
            if (!encode_2d(command, impl_->combine_halation, source_width, source_height,
                           [&](id<MTLComputeCommandEncoder> e) {
                               [e setBuffer:prepared offset:0 atIndex:0];
                               [e setBuffer:highlight offset:0 atIndex:1];
                               [e setBuffer:near_a offset:0 atIndex:2];
                               [e setBuffer:far_a offset:0 atIndex:3];
                               [e setBytes:&spatial length:sizeof(spatial) atIndex:4];
                           })) {
                error = "could not encode Filmviz Metal halation combine";
                return false;
            }
            p.reserved_header[0] = 1u;
        }
        id<MTLBuffer> dense_a = nil, dense_b = nil;
        std::size_t weight_buffer_bytes = 0;
        const NSUInteger residual_bytes = use_grain ? static_cast<NSUInteger>(render_width) * render_height
                                                          * sizeof(float) * 4u
                                                    : sizeof(float) * 4u;
        id<MTLBuffer> negative_residual = scratch(impl_->negative_residual, residual_bytes, temporary_options);
        id<MTLBuffer> print_residual = scratch(impl_->print_residual, residual_bytes, temporary_options);
        if (!negative_residual || !print_residual) {
            error = "could not allocate Filmviz grain residual buffers";
            return false;
        }
        FilmvizDirectParams direct_p = p;
        id<MTLBuffer> direct_destination = (__bridge id<MTLBuffer>)destination.buffer;
        if (use_mtf || use_grain) {
            const NSUInteger bytes = static_cast<NSUInteger>(render_width) * render_height * sizeof(float) * 4u;
            const std::uint64_t dense_row_bytes = static_cast<std::uint64_t>(render_width) * sizeof(float) * 4u;
            if (dense_row_bytes > uint32_max) {
                error = "Filmviz Metal render row exceeds the GPU parameter layout";
                return false;
            }
            dense_a = scratch(impl_->dense_a, bytes, temporary_options);
            dense_b = scratch(impl_->dense_b, bytes, temporary_options);
            if (!dense_a || !dense_b) {
                error = "could not allocate Filmviz Metal MTF buffers";
                return false;
            }
            direct_destination = dense_a;
            direct_p.destination_x1 = render_x1;
            direct_p.destination_y1 = render_y1;
            direct_p.destination_x2 = render_x2;
            direct_p.destination_y2 = render_y2;
            direct_p.destination_row_bytes = static_cast<std::uint32_t>(dense_row_bytes);
        }
        if (!encode_2d(command,
                       impl_->diagnostic_stage != 0 ? impl_->diagnostic_pipeline
                                                    : (split ? impl_->split_pipeline : impl_->pipeline),
                       render_width, render_height, [&](id<MTLComputeCommandEncoder> e) {
                           [e setBuffer:converted offset:0 atIndex:0];
                           [e setBuffer:direct_destination offset:0 atIndex:1];
                           [e setBuffer:impl_->negative_exposure offset:0 atIndex:2];
                           [e setBuffer:impl_->negative_density offset:0 atIndex:3];
                           [e setBuffer:impl_->status_m offset:0 atIndex:4];
                           [e setBuffer:impl_->print_exposure offset:0 atIndex:5];
                           [e setBuffer:impl_->print_density offset:0 atIndex:6];
                           [e setBuffer:impl_->viewer offset:0 atIndex:7];
                           [e setBuffer:impl_->curves offset:0 atIndex:8];
                           [e setBuffer:impl_->rgb_scale offset:0 atIndex:9];
                           [e setBuffer:impl_->rgb_data offset:0 atIndex:10];
                           [e setBuffer:impl_->rgb_forward offset:0 atIndex:11];
                           [e setBuffer:impl_->negative_granularity offset:0 atIndex:12];
                           [e setBuffer:impl_->print_granularity offset:0 atIndex:13];
                           [e setBytes:&direct_p length:sizeof(direct_p) atIndex:14];
                           [e setBuffer:prepared offset:0 atIndex:15];
                           [e setBuffer:negative_residual offset:0 atIndex:16];
                           [e setBuffer:print_residual offset:0 atIndex:17];
                           if (split) {
                               [e setBuffer:split_calibration offset:0 atIndex:18];
                               [e setBytes:&impl_->split_params length:sizeof(SplitCacheParams) atIndex:19];
                               [e setBuffer:split_print offset:0 atIndex:20];
                           }
                       })) {
            error = "could not encode Filmviz direct Metal render";
            return false;
        }
        const auto filter = [&](id<MTLBuffer> input, float negative_amount, float print_amount, bool gamma24,
                                bool signed_residual, id<MTLBuffer> __strong& weight_slot) {
            SpatialResponseModel::Settings settings_mtf;

            settings_mtf.image_width_mm = settings.image_width_mm;
            settings_mtf.negative_amount = negative_amount;
            settings_mtf.print_amount = print_amount;
            settings_mtf.sampling_width_pixels = static_cast<int>(source_width);

            std::array<std::vector<float>, 3> channel_weights;

            if (!impl_->spatial_response.kernels(static_cast<int>(render_width), settings_mtf, channel_weights))
                return false;

            std::vector<float> weights;

            for (const auto& channel : channel_weights)
                weights.insert(weights.end(), channel.begin(), channel.end());
            if (weights.empty())
                return false;

            const NSUInteger weight_bytes = weights.size() * sizeof(float);

            id<MTLBuffer> weight_buffer = scratch(weight_slot, weight_bytes, MTLResourceStorageModeShared);

            if (!weight_buffer)
                return false;

            std::memcpy(weight_buffer.contents, weights.data(), weight_bytes);
            weight_buffer_bytes += weight_buffer.length;
            spatial.width = render_width;
            spatial.height = render_height;
            spatial.radius = static_cast<std::uint32_t>(channel_weights[0].size() / 2u);
            spatial.gamma24 = gamma24 ? 1u : 0u;
            spatial.reserved[0] = signed_residual ? 1u : 0u;
            spatial.horizontal = 1;

            if (!encode_2d(command, impl_->mtf, render_width, render_height, [&](id<MTLComputeCommandEncoder> e) {
                    [e setBuffer:input offset:0 atIndex:0];
                    [e setBuffer:dense_b offset:0 atIndex:1];
                    [e setBuffer:weight_buffer offset:0 atIndex:2];
                    [e setBytes:&spatial length:sizeof(spatial) atIndex:3];
                }))
                return false;

            spatial.horizontal = 0;

            return encode_2d(command, impl_->mtf, render_width, render_height, [&](id<MTLComputeCommandEncoder> e) {
                [e setBuffer:dense_b offset:0 atIndex:0];
                [e setBuffer:input offset:0 atIndex:1];
                [e setBuffer:weight_buffer offset:0 atIndex:2];
                [e setBytes:&spatial length:sizeof(spatial) atIndex:3];
            });
        };
        if (use_mtf
            && !filter(dense_a, settings.negative_mtf_amount, print_mtf_amount, settings.output_profile == 1, use_grain,
                       impl_->mtf_weights)) {
            error = "could not encode Filmviz image MTF";
            return false;
        }
        if (use_grain && print_mtf_amount > 0.0f
            && !filter(negative_residual, 0.0f, print_mtf_amount, false, true, impl_->grain_weights)) {
            error = "could not encode Filmviz negative grain MTF";
            return false;
        }
        if (use_mtf || use_grain) {
            if (!encode_2d(command, impl_->copy_dense, render_width, render_height, [&](id<MTLComputeCommandEncoder> e) {
                    [e setBuffer:dense_a offset:0 atIndex:0];
                    [e setBuffer:(__bridge id<MTLBuffer>)destination.buffer offset:0 atIndex:1];
                    [e setBytes:&p length:sizeof(p) atIndex:2];
                    [e setBuffer:negative_residual offset:0 atIndex:3];
                    [e setBuffer:print_residual offset:0 atIndex:4];
                })) {
                error = "could not encode Filmviz grain composite";
                return false;
            }
        }
        id<MTLBuffer> output_staging = nil;
        id<MTLCommandBuffer> final_command = nil;
        if (settings.output_profile > 1 && !adx_bits) {
            // Convert only the rendered rectangle, preserving alpha and untouched pixels.
            id<MTLBuffer> output = (__bridge id<MTLBuffer>)destination.buffer;
            const NSUInteger row_bytes = static_cast<NSUInteger>(render_width) * 4u * sizeof(float);
            id<MTLBuffer> staging = scratch(impl_->output_staging, row_bytes * render_height,
                                            MTLResourceStorageModeShared);
            if (!staging) {
                error = "could not allocate OCIO output buffer";
                return false;
            }
            output_staging = staging;
            id<MTLBlitCommandEncoder> download = [command blitCommandEncoder];
            for (NSUInteger y = 0; y < render_height; ++y) {
                const NSUInteger offset = (render_y1 - destination.y1 + y) * destination.row_bytes
                                          + (render_x1 - destination.x1) * 4u * sizeof(float);
                [download copyFromBuffer:output
                            sourceOffset:offset
                                toBuffer:staging
                       destinationOffset:y * row_bytes
                                    size:row_bytes];
            }
            [download endEncoding];
            [command commit];
            [command waitUntilCompleted];
            if (command.status == MTLCommandBufferStatusError) {
                error = "could not download OCIO output";
                return false;
            }
            try {
                impl_->output_transform->apply(static_cast<float*>(staging.contents), render_width, render_height, 4,
                                               row_bytes);
            } catch (const std::exception& exception) {
                error = exception.what();
                return false;
            }
            id<MTLCommandBuffer> upload = [queue commandBuffer];
            id<MTLBlitCommandEncoder> blit = [upload blitCommandEncoder];
            for (NSUInteger y = 0; y < render_height; ++y) {
                const NSUInteger offset = (render_y1 - destination.y1 + y) * destination.row_bytes
                                          + (render_x1 - destination.x1) * 4u * sizeof(float);
                [blit copyFromBuffer:staging
                         sourceOffset:y * row_bytes
                             toBuffer:output
                    destinationOffset:offset
                                 size:row_bytes];
            }
            [blit endEncoding];
            final_command = upload;
        }
        else {
            final_command = command;
        }
        const auto completion = std::make_shared<RenderCompletion>();
        [final_command addCompletedHandler:^(id<MTLCommandBuffer> finished) {
            const std::lock_guard<std::mutex> lock(completion->mutex);
            completion->failed = finished.status == MTLCommandBufferStatusError;
            if (completion->failed) {
                // Record Metal's reason; the next render reports the failure to the host.
                NSError* gpu_error = finished.error;
                FilmvizOfxLog::write("metal_command_error",
                                     std::string("code=") + std::to_string(gpu_error ? gpu_error.code : 0)
                                         + " domain=" + (gpu_error ? gpu_error.domain.UTF8String : "none")
                                         + " message=" + (gpu_error ? gpu_error.localizedDescription.UTF8String : "none"));
            }
            completion->done = true;
            completion->ready.notify_all();
        }];
        [final_command commit];
        impl_->last_render_completion = completion;
        if (FilmvizOfxLog::memory_enabled()) {
            const std::size_t temporary_bytes = (use_halation ? prepared.length + highlight.length + near_a.length
                                                                    + near_b.length + far_a.length + far_b.length
                                                              : 0)
                                                + negative_residual.length + print_residual.length + dense_a.length
                                                + dense_b.length + weight_buffer_bytes + output_staging.length;
            log_metal_memory("memory_metal_temporary", device, temporary_bytes, converted.length);
        }
        return true;
    }  // @autoreleasepool
}
