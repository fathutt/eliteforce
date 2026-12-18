#version 450

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

//layout(constant_id = 0) const float gamma = 1.0;
//layout(constant_id = 1) const float obScale = 2.0;
//layout(constant_id = 2) const float greyscale = 0.0;
layout(constant_id = 3) const float threshold = 0.6;
//layout(constant_id = 4) const float factor = 0.5;
layout(constant_id = 5) const int extract_mode = 0;
layout(constant_id = 6) const int base_modulate = 0;

//const vec3 sRGB = { 0.2126, 0.7152, 0.0722 };

void main() {
	vec3 base = max( texture(texture0, frag_tex_coord).rgb, vec3(0.0) );
	const vec3 luma = vec3( 0.2126, 0.7152, 0.0722 );

	float br;
	if ( extract_mode == 1 ) {
		br = ( base.r + base.g + base.b ) * 0.33333333;
	} else if ( extract_mode == 2 ) {
		br = dot( luma, base );
	} else {
		br = max( base.r, max( base.g, base.b ) );
	}

	// PBR-31: threshold subtraction with tight quadratic soft-knee so default
	// threshold 1.2 (knee = 0.18 -> start 1.02 > 1.0) never blooms SDR surfaces
	// or UI/menu 3D previews, only genuine linear HDR energy above 1.0.
	float knee = threshold * 0.15;
	float soft = clamp( br - threshold + knee, 0.0, 2.0 * knee );
	soft = ( soft * soft ) / max( 4.0 * knee, 1e-5 );
	float contrib = max( soft, br - threshold ) / max( br, 1e-5 );

	if ( contrib > 0.0 ) {
		vec3 extracted = base * contrib;
		if ( base_modulate == 1 ) {
			extracted *= extracted;
		} else if ( base_modulate != 0 ) {
			extracted *= dot( luma, extracted );
		}
		out_color = vec4( extracted, 1.0 );
	} else {
		out_color = vec4( 0.0 );
	}
}