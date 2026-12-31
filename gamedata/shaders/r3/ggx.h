#ifndef GGX_H
#define GGX_H
// GGX D * visibility * N.L * pi. Both directions point away from the surface.
float	ggx_lobe( float3 n, float3 v, float3 l, float a )
{
	float3	h		= normalize( l + v );
	float	nh		= saturate( dot(n, h) );
	float	nl		= saturate( dot(n, l) );
	float	nv		= max( dot(n, v), 0.001 );
	float	a2		= a * a;
	float	d		= nh * nh * (a2 - 1) + 1;
	float	k		= a * 0.5;
	float	vis		= 0.25 / ( (nl * (1 - k) + k) * (nv * (1 - k) + k) );
	return	a2 / ( d * d ) * vis * nl;
}
#endif
