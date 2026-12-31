#ifdef MODEL_GGX
uniform float4 ggx_params; // smoothness, normalized response index, enabled, unused
#if MODEL_GGX >= 2
Texture2D s_ggx_map;
#endif

void apply_model_ggx(inout f_deffer o, float2 uv, float3 normal, float mtl)
{
	float gloss = ggx_params.x;
#if MODEL_GGX >= 2
	float4 map = s_ggx_map.Sample(smp_base, uv);
#endif
	if (ggx_params.z == 0) return;

#if MODEL_GGX == 3
	// Linear RGB specular and alpha gloss share a single parallax-corrected
	// sample. Keep Y in the original mask so wetness still adds neutral light.
	gloss *= map.a;
	float y = dot(map.rgb, float3(0.25, 0.5, 0.25));
	o.C.w = y;
	float2 coCg = float2(0.5 * (map.r - map.b), map.g - y);
	// Each channel occupies codes 1..255. Zero marks a stock bump mask.
	o.chroma = (128.0 + coCg * 254.0) / 255.0;
#elif MODEL_GGX == 2
	gloss *= map.r;
#endif

#ifdef GBUFFER_OPTIMIZATION
	o.position.xy = ggx_pack_normal(normal, float2(gloss, ggx_params.y));
#else
	// Negative W marks GGX. Use FP16 exponents 1..16 for the response index.
	uint g = uint(round(saturate(gloss) * 31));
	uint m = uint(clamp(mtl * (31.0 / 1.333333333), 0.0, 31.0));
	uint index = uint(round(saturate(ggx_params.y) * 15));
	o.position.w = asfloat(0x80000000u | ((113u + index) << 23) | (m << 18) | (g << 13));
#endif
	// Leave the mask unscaled until combine, where the two gains are independent.
}
#endif
