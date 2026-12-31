#ifndef	LMODEL_H
#define LMODEL_H

#include "common.h"
#include "ggx.h"

// Matches ggx_response_table. The G-buffer stores the index as a UNORM4.
uniform float4 ggx_responses[16]; // direct mask, environment mask, Fresnel, environment gain
float4 ggx_response(float2 ggx)
{
	return ggx_responses[uint(round(saturate(ggx.y) * 15))];
}

// V and L point away from the surface. Keep the diffuse LUT and light
// attenuation; combine multiplies the direct lobe by the texture mask.
float model_specular(float legacy, float2 ggx, float3 N, float3 V, float3 L, float3 H)
{
	[branch] if (ggx.x < 0) return legacy;
	float rough = 1 - ggx.x;
	float a = max(rough * rough, 0.045);
	float fresnel = 0.04 + 0.96 * ggx_response(ggx).z * pow(1 - saturate(dot(V, H)), 5);
	return min(ggx_lobe(N, V, L, a) * fresnel, 8.0);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Lighting formulas			// 
float4 plight_infinity( float m, float3 pnt, float3 normal, float3 light_direction, float2 ggx )
{
  	float3 N			= normal;							// normal 
  	float3 V 		= -normalize	(pnt);					// vector2eye
  	float3 L 		= -light_direction;						// vector2light
  	float3 H			= normalize	(L+V);						// float-angle-vector 
//	return tex3D 		(s_material,	float3( dot(L,N), dot(H,N), m ) );		// sample material
	float4 light = s_material.Sample( smp_material, float3( dot(L,N), dot(H,N), m ) ).xxxy;
	light.w = model_specular(light.w, ggx, N, V, L, H);
	return light;
}
/*
float plight_infinity2( float m, float3 pnt, float3 normal, float3 light_direction )
{
  	float3 N		= normal;							// normal 
  	float3 V 	= -normalize		(pnt);		// vector2eye
  	float3 L 	= -light_direction;					// vector2light
 	float3 H		= normalize			(L+V);			// float-angle-vector 
	float3 R     = reflect         	(-V,N);
	float 	s	= saturate(dot(L,R));
			s	= saturate(dot(H,N));
	float 	f 	= saturate(dot(-V,R));
			s  *= f;
	float4	r	= tex3D 			(s_material,	float3( dot(L,N), s, m ) );	// sample material
			r.w	= pow(saturate(s),4);
  	return	r	;
}
*/

float4 plight_local( float m, float3 pnt, float3 normal, float3 light_position, float light_range_rsq, out float rsqr, float2 ggx )
{
  	float3 N		= normal;							// normal 
  	float3 L2P 	= pnt-light_position;                         		// light2point 
  	float3 V 	= -normalize	(pnt);					// vector2eye
  	float3 L 	= -normalize	((float3)L2P);					// vector2light
  	float3 H		= normalize	(L+V);						// float-angle-vector
		rsqr	= dot		(L2P,L2P);					// distance 2 light (squared)
  	float  att 	= saturate	(1 - rsqr*light_range_rsq);			// q-linear attenuate
//	float4 light	= tex3D		(s_material, float3( dot(L,N), dot(H,N), m ) ); 	// sample material
	float4 light	= s_material.Sample( smp_material, float3( dot(L,N), dot(H,N), m ) ).xxxy;		// sample material
	light.w = model_specular(light.w, ggx, N, V, L, H);
	return att*light;
}

//	TODO: DX10: Remove path without blending
float4 blendp( float4 value, float4 tcp)
{
//	#ifndef FP16_BLEND  
//		value 	+= (float4)tex2Dproj 	(s_accumulator, tcp); 	// emulate blend
//	#endif
	return 	value;
}

float4 blend( float4 value, float2 tc)
{
//	#ifndef FP16_BLEND  
//		value 	+= (float4)tex2D 	(s_accumulator, tc); 	// emulate blend
//	#endif
	return 	value;
}

#endif