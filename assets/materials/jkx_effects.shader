// Materials we wrote, for effects that used to be drawn with retail art.
//
// Nothing here is converted from a retail .shader. That is not a style rule:
// the game's data is licensed and a translation of it is a derivative, so a
// material that came out of assets1/shaders cannot live in this repository
// even if it would be easy to write down.

// The personal shield, as a refraction rather than a film.
//
// Retail drew gfx/misc/personalshield: two additive passes of one texture,
// tcGen environment plus tcMod rotate and turb, over the whole body. It has no
// relationship to what is behind the character - it is a pattern that swims
// across him - and that is what made it read as a 2003 effect even in 2003.
//
// This is drawn on the character's own silhouette with RF_DISTORTION, so what
// the player sees is the room behind the man bending around him. There is no
// image: the refraction shader type replaces the stage's texture with the
// extracted frame, so $whiteimage is a placeholder that never reaches a pixel,
// and the stage exists to carry the blend and the entity's colour and alpha.
//
// Two sided because a shell is only convincing if its far side refracts too,
// and the refraction pipeline forces two-sided anyway - written here so the
// material says what it means when it is read on its own.
gfx/jkx/shield
{
	cull	twosided
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen entity
		alphaGen entity
	}
}
