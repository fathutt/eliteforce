#version 450
#extension GL_GOOGLE_include_directive : enable

#include "global.h"

// FX-17 / VOL-12 / VOL-07: Vertex-less Vulkan instanced FX billboard, oriented
// quad, camera-aligned ribbon/line, and velocity-streak expander reading 80B
// records from VK_DESC_UNIFORM_FX_INSTANCES_BINDING (std430 SSBO).

struct GpuFxInstance {
	vec4 posRadius;   // xyz = world pos (or ribbon start), w = radius / widthStart
	vec4 axisOrEnd;   // billboard/quad: xyz=normal, w=rotRad; ribbon/line/streak: xyz=end, w=widthEnd
	vec4 color;       // linear/HDR rgba (rgb > 1.0 feeds CoD:AW bloom)
	vec4 fxParams;    // x=mode (0=billboard,1=oriented,2=ribbon,3=streak), y=softDist, z=stScale, w=seed
	vec4 fireParams;  // VOL-12: x=cols+rows*256, y=frame, z=erosion, w=uvDistortion
};

layout(set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_CAMERA_BINDING) uniform Camera {
	vkUniformCamera_t u_camera;
};

layout(std430, set = VK_DESC_UNIFORM, binding = VK_DESC_UNIFORM_FX_INSTANCES_BINDING) readonly buffer FxInstances {
	GpuFxInstance u_fxInstances[];
};

layout(push_constant) uniform Transform {
	mat4 mvp;
	float renderMode; // > 0.5 indicates additive blend for soft-particle attenuation
};

layout(location = 0) out vec2 frag_uv;
layout(location = 1) out vec4 frag_color;
layout(location = 2) out vec4 frag_fxParams;
layout(location = 3) out vec4 frag_fireParams;

out gl_PerVertex {
	vec4 gl_Position;
};

// 6 vertices -> 2 triangles of a unit quad.
const vec2 kQuadCorner[6] = vec2[6](
	vec2( -1.0, -1.0 ),
	vec2(  1.0, -1.0 ),
	vec2(  1.0,  1.0 ),
	vec2( -1.0, -1.0 ),
	vec2(  1.0,  1.0 ),
	vec2( -1.0,  1.0 )
);

const vec2 kQuadUv[6] = vec2[6](
	vec2( 0.0, 0.0 ),
	vec2( 1.0, 0.0 ),
	vec2( 1.0, 1.0 ),
	vec2( 0.0, 0.0 ),
	vec2( 1.0, 1.0 ),
	vec2( 0.0, 1.0 )
);

void main() {
	int vid = gl_VertexIndex % 6;
	vec2 corner = kQuadCorner[vid];
	vec2 uv = kQuadUv[vid];

	GpuFxInstance inst = u_fxInstances[gl_InstanceIndex];
	int modeRaw = int( inst.fxParams.x + 0.5 );
	int mode = modeRaw & 7;

	vec3 worldPos = inst.posRadius.xyz;

	if ( mode == 0 ) {
		// Mode 0: Camera-facing billboard with optional in-plane rotation.
		// Extract world-space camera right/up from Vulkan Y-flipped mvp.
		vec3 camRight = normalize( vec3( mvp[0][0], mvp[1][0], mvp[2][0] ) + vec3( 1e-6, 0.0, 0.0 ) );
		vec3 camUp    = normalize( vec3( -mvp[0][1], -mvp[1][1], -mvp[2][1] ) + vec3( 0.0, 0.0, 1e-6 ) );
		float ang = inst.axisOrEnd.w;
		float c = cos( ang );
		float s = sin( ang );
		vec2 rc = vec2( corner.x * c - corner.y * s, corner.x * s + corner.y * c );
		float rad = inst.posRadius.w;
		worldPos += ( camRight * rc.x + camUp * rc.y ) * rad;
	} else if ( mode == 1 ) {
		// Mode 1: World-oriented quad perpendicular to axisOrEnd.xyz normal.
		vec3 n = normalize( inst.axisOrEnd.xyz + vec3( 0.0, 0.0, 1e-6 ) );
		vec3 ref = ( abs( n.z ) < 0.99 ) ? vec3( 0.0, 0.0, 1.0 ) : vec3( 1.0, 0.0, 0.0 );
		vec3 tangent = normalize( cross( ref, n ) );
		vec3 bitangent = cross( n, tangent );
		float ang = inst.axisOrEnd.w;
		float c = cos( ang );
		float s = sin( ang );
		vec2 rc = vec2( corner.x * c - corner.y * s, corner.x * s + corner.y * c );
		float rad = inst.posRadius.w;
		worldPos += ( tangent * rc.x + bitangent * rc.y ) * rad;
	} else if ( mode == 4 ) {
		// RND-01: Star Trek EnergyBeam -- camera-aligned strip from p0 to p1 with
		// collinear-safe fallback and U along beam / V across beam (matching EF2 beam textures).
		vec3 p0 = inst.posRadius.xyz;
		vec3 p1 = inst.axisOrEnd.xyz;
		vec3 seg = p1 - p0;
		float segLen = length( seg );
		vec3 segDir = ( segLen > 1e-4 ) ? ( seg / segLen ) : vec3( 1.0, 0.0, 0.0 );
		vec3 endPt = ( corner.y > 0.0 ) ? p1 : p0;
		float halfW = ( corner.y > 0.0 ) ? inst.axisOrEnd.w : inst.posRadius.w;
		// Expand outer quad 1.5x so the fragment shader draws both the tight incandescent
		// core and the soft atmospheric plasma halo without clipping or bloating stacked beams.
		float envelopeW = halfW * 1.5;
		if ( envelopeW > 0.0 ) {
			vec4 endClip = mvp * vec4( endPt, 1.0 );
			envelopeW = max( envelopeW, max( endClip.w, 0.0 ) * 0.0022 );
		}
		vec3 toEye = u_camera.viewOrigin.xyz - endPt;
		vec3 side = cross( segDir, toEye );
		float sideLen = length( side );
		if ( sideLen < 1e-3 ) {
			// Collinear first-person phaser ray: fall back to camera up so beam never collapses.
			vec3 camUp = normalize( vec3( -mvp[0][1], -mvp[1][1], -mvp[2][1] ) + vec3( 0.0, 0.0, 1e-6 ) );
			side = cross( segDir, camUp );
			sideLen = length( side );
		}
		side = ( sideLen > 1e-5 ) ? ( side / sideLen ) : vec3( 0.0, 1.0, 0.0 );
		worldPos = endPt + side * ( corner.x * envelopeW );
		float stScale = max( inst.fxParams.z, 0.001 );
		uv = vec2( ( corner.y > 0.0 ) ? stScale : 0.0, ( corner.x > 0.0 ) ? 1.0 : 0.0 );
	} else {
		// Mode 2 (ribbon/line) & Mode 3 (velocity streak): camera-aligned strip from p0 to p1.
		vec3 p0 = inst.posRadius.xyz;
		vec3 p1 = inst.axisOrEnd.xyz;
		vec3 seg = p1 - p0;
		float segLen = length( seg );
		vec3 segDir = ( segLen > 1e-4 ) ? ( seg / segLen ) : vec3( 0.0, 0.0, 1.0 );
		vec3 endPt = ( corner.y > 0.0 ) ? p1 : p0;
		float halfW = ( corner.y > 0.0 ) ? inst.axisOrEnd.w : inst.posRadius.w;
		if ( halfW > 0.0 ) {
			// Keep razor-thin spark lines/tails (>= 1 px) visible at 1080p/1440p without altering thicker bolts.
			vec4 endClip = mvp * vec4( endPt, 1.0 );
			halfW = max( halfW, max( endClip.w, 0.0 ) * 0.0010 );
		}
		vec3 toEye = u_camera.viewOrigin.xyz - endPt;
		vec3 side = cross( segDir, toEye );
		float sideLen = length( side );
		side = ( sideLen > 1e-5 ) ? ( side / sideLen ) : vec3( 1.0, 0.0, 0.0 );
		worldPos = endPt + side * ( corner.x * halfW );
		float stScale = max( inst.fxParams.z, 0.001 );
		uv = vec2( ( corner.x > 0.0 ) ? 1.0 : 0.0, ( corner.y > 0.0 ) ? stScale : 0.0 );
	}

	gl_Position = mvp * vec4( worldPos, 1.0 );
	frag_uv = uv;
	frag_color = inst.color;
	frag_fxParams = vec4( inst.fxParams.x, inst.fxParams.y, renderMode, inst.fxParams.w );
	frag_fireParams = inst.fireParams;
}
