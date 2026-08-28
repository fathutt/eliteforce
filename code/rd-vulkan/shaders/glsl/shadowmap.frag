#version 450

// The shadow map, made visible.
//
// A depth attachment is invisible to every screenshot this project takes, so
// without this the shadow ladder would be four steps each resting on a claim
// nothing can check. It draws the map into a corner of the colour buffer, which
// is where the bench reads its frames from.
//
// The contrast stretch is the whole trick. A perspective depth buffer spends
// almost all of its range on the first few units in front of the near plane, so
// a room ten metres deep comes out as a uniform sheet of 0.999 and looks
// identical whether it was filled or cleared. Linearising with the near and far
// planes puts the geometry back where the eye expects it.

layout(set = 0, binding = 0) uniform sampler2D texture0;

layout(location = 0) in vec2 frag_tex_coord;

layout(location = 0) out vec4 out_color;

// Matching R_SetupShadowMatrices. Push constants rather than specialization
// constants because the far plane is the light's radius and changes per light.
layout(push_constant) uniform Push {
	float zNear;
	float zFar;

	// WHICH LIGHT'S SIX TILES, as an offset and a scale down the image. The
	// atlas holds r_shadowMapLights cubes stacked one under the other and this
	// quad covers all of them, so without these two the corner box would show
	// every light squashed into the space one used to have.
	float slotOffset;
	float slotScale;
} push;

void main() {
	vec2 at = vec2( frag_tex_coord.x,
		frag_tex_coord.y * push.slotScale + push.slotOffset );

	float d = texture(texture0, at).r;

	// Nothing was drawn here: the clear value, straight through. Shown as pure
	// blue rather than as white, so "the map is empty" and "the map is full of
	// distant geometry" are not the same picture.
	if ( d >= 1.0 ) {
		out_color = vec4(0.0, 0.0, 1.0, 1.0);
		return;
	}

	float linear = (2.0 * push.zNear * push.zFar)
		/ (push.zFar + push.zNear - (2.0 * d - 1.0) * (push.zFar - push.zNear));

	out_color = vec4(vec3(1.0 - clamp(linear / push.zFar, 0.0, 1.0)), 1.0);
}
