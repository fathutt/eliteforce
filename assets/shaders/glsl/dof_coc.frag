#version 450

// FX-03: Half-res Circle of Confusion + HDR scene colour downsample.
// Outputs RGB = HDR scene colour, A = signed CoC in [-1..+1] (<0 near, >0 far).

layout(set = 0, binding = 0) uniform sampler2D scene_color;
layout(set = 1, binding = 0) uniform sampler2D scene_depth;

layout(push_constant) uniform Push {
	float depthB;
	float depthC;
	float focusDist;
	float focusRange;
	float invAperture;
	float maxBlur;
	float invW;
	float invH;
	float pad;
};

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

float LinearDepth( float rawD )
{
	// RG-30: Reversed-Z depth runs 1.0 (near) -> 0.0 (far/sky).
	// Cleared sky depth is exact 0.0; keep threshold at 0.0 so distant objects
	// at 50000u (rawD ~ 1.9e-5 in float32) are not misclassified as sky.
	if ( rawD <= 0.0 || depthC == 0.0 ) {
		return 100000.0;
	}
	return abs( depthC / max( abs( rawD + depthB ), 1e-7 ) );
}

void main()
{
	vec3 col = max( texture( scene_color, tex_coord ).rgb, vec3( 0.0 ) );

	// 4-tap depth sample at the half-res texel footprint; take the nearest depth
	// so foreground edges do not lose their near-field CoC silhouette.
	vec2 h = vec2( invW, invH ) * 0.5;
	float d0 = texture( scene_depth, tex_coord + vec2( -h.x, -h.y ) ).r;
	float d1 = texture( scene_depth, tex_coord + vec2(  h.x, -h.y ) ).r;
	float d2 = texture( scene_depth, tex_coord + vec2( -h.x,  h.y ) ).r;
	float d3 = texture( scene_depth, tex_coord + vec2(  h.x,  h.y ) ).r;
	// RG-30: In Reversed-Z (1 near, 0 far), the nearest surface has the LARGEST raw depth.
	float dNear = max( max( d0, d1 ), max( d2, d3 ) );

	float dist = LinearDepth( dNear );

	// CAM-04: Optical thin-lens CoC with an explicit sharp focal band around focusDist.
	// Within +/- focusRange*0.5, CoC is strictly zero (100% sharp subject). Beyond the band,
	// CoC ramps gently via excess / (dist + focusRange) so midground stays natural and only
	// deep background / very close foreground separates softly.
	float delta = dist - focusDist;
	float halfBand = max( focusRange, 1.0 ) * 0.5;
	float excess = max( abs( delta ) - halfBand, 0.0 );
	float signDir = ( delta >= 0.0 ) ? 1.0 : -1.0;
	float denom = max( dist, focusDist * 0.35 ) + max( focusRange, 1.0 );
	float cocMag = clamp( ( excess / max( denom, 1.0 ) ) * invAperture * 2.2, 0.0, 1.0 );
	float coc = signDir * cocMag;

	out_color = vec4( col, coc );
}
