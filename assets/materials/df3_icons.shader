// The icon sheets.
//
// Two sheets, and the difference between them is what their texels MEAN.
//
// icons/colour is a picture: one image with several icons drawn on it, drawn
// the way any image is. It needs no material at all - the engine would make one
// for it - and it has one anyway, so that the two sheets sit side by side and
// somebody adding a third can see what the choice was.
//
// icons/shape is a signed distance field, the same kind the fonts are set from.
// Its texels are not colours; they are how far each texel is from the outline of
// the icon that covers it. Sampled as a picture that is a grey smear, so the
// material says df3DistanceField and the stage is drawn with the shader that
// resolves one instead. What comes back is the colour the interface asked for,
// with the icon's own coverage in alpha - so an icon in this sheet has no colour
// of its own and takes whatever the style sheet gives it.
//
// Both sheets are built by tools/iconsgen/icons.py out of the SVG under
// assets/icons. Nothing here is retail art; there is none left in the
// interface.

icons/shape
{
	nomipmaps
	nopicmip
	df3DistanceField
	{
		map icons/shape.png
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen vertex
		alphaGen vertex
	}
}

icons/colour
{
	nomipmaps
	nopicmip
	{
		map icons/colour.png
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen vertex
		alphaGen vertex
	}
}
