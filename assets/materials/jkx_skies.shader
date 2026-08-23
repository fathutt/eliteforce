// Sky materials we redefine, by the names the game already uses.
//
// WHAT THIS FILE IS. Each block below carries the name of a retail material and
// replaces it. That is the only way to put anything on a level whose .bsp and
// whose .shader we cannot touch, and it works because a loose file in
// base/shaders beats one inside a pk3 - measured, in four runs, and guarded by
// the lanes smokeoverride and smokeoverrideloose.
//
// WHAT IS OURS AND WHAT IS NOT. The cloud stage is ours: our picture, our
// motion. Everything above it is a functional declaration - what kind of
// surface this is, which box hangs on it, how high the cloud dome sits - and it
// is here so that NOTHING changes except the layer. A shim that quietly dropped
// notc would compress the game's own sky box and make the picture worse while
// claiming to improve it. None of it is copied from their file; it is the set
// of properties the level depends on, written out.
//
// The box images are named, not included. Naming a file is a reference; the
// game's own art stays the game's own.

// textures/skies/kejim - the outdoor sky of kejim_post, the first level of the
// game. The box is desert2, and the cloud height of 512 was already in the
// retail declaration: the dome has always been described, and nothing was ever
// drawn on it, because a cloud layer needs a stage and that material has none.
//
// Not kejim_base, and not textures/skies/ships: both of those are space seen
// through a window, and weather in space is worse than no weather.
//
// A SIDE EFFECT WORTH KNOWING. The box's own faces do not match each other -
// measured on the retail images, the -X face is 28% darker in its upper half
// than the two beside it, at the same hue - so on a wide screen there is a
// visible panel in the sky with a straight vertical edge. A layer drawn across
// the whole dome puts one continuous thing over all six faces and takes the
// edge out of the eye's way. That is a repair, not the reason, but it is the
// part a player will notice first.
textures/skies/kejim
{
	qer_editorimage	textures/jkx/clouds_kejim
	surfaceparm	sky
	surfaceparm	noimpact
	surfaceparm	nomarks
	surfaceparm	metalsteps
	notc
	q3map_nolightmap
	skyParms	textures/skies/desert2 512 -
	{
		map textures/jkx/clouds_kejim
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		// Slow, and slower still across than along. A cloud layer that can be
		// seen to move is a cloud layer that is moving too fast: the eye should
		// find it changed after looking away, not watch it slide.
		tcMod scroll 0.006 0.0016
	}
}
