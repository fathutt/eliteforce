#version 450
#extension GL_EXT_multiview : require

// One triangle over the whole target, drawn into all six faces of the cube at
// once: the pass that uses it is multiview with every face a view (RG-09), and
// gl_ViewIndex is the face. This used to be a geometry shader that emitted the
// triangle six times and set gl_Layer - a stage some devices do not have, and
// the slowest way there is to replicate a primitive.
layout (location = 0) out vec2 frag_tex_coord;
layout (location = 1) flat out int face;

void main()
{
	vec2 position = vec2(2.0 * float(gl_VertexIndex & 2) - 1.0, 4.0 * float(gl_VertexIndex & 1) - 1.0);
	gl_Position = vec4(position, 0.0, 1.0);
	frag_tex_coord = position;
	face = int(gl_ViewIndex);
}
