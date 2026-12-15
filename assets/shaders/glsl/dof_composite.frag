#version 450

// FX-03: Full-res alpha-composite of half-res disc bokeh over the HDR scene.
// In-focus pixels discard completely so native full-res sharpness is preserved.

layout(set = 0, binding = 0) uniform sampler2D bokeh_texture;

layout(location = 0) in vec2 tex_coord;
layout(location = 0) out vec4 out_color;

void main()
{
	vec4 b = texture( bokeh_texture, tex_coord );
	float alpha = smoothstep( 0.06, 0.35, b.a );
	if ( alpha <= 0.001 ) {
		discard;
	}
	out_color = vec4( max( b.rgb, vec3( 0.0 ) ), alpha );
}
