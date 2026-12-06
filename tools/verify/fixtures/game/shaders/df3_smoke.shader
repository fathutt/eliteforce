// The one shader R_Init needs to exist before it will finish.
df3/smoke
{
	{
		map $whiteimage
	}
}

// The console background. Without one the engine draws its default - which in
// a fixture with no assets is white - and white text on it is invisible, which
// cost an hour of looking for a clipping bug that was not there.
console
{
	{
		map $whiteimage
		rgbGen const ( 0.05 0.05 0.08 )
	}
}

// cl_main.cpp and ui_main.cpp both register "white", and the client fills the
// black bars beside the fitted frame with it. Without this definition it
// resolves to the default shader, which ignores the colour RE_StretchPic asks
// for - so the bars came out white, and a menu asking for a transparent
// background got an opaque one. The fixture was measuring the engine's
// behaviour when a shader it needs is absent, which is not the case worth
// measuring.
//
// rgbGen vertex is the whole point: it is what lets the caller's colour
// through.
white
{
	{
		map $whiteimage
		rgbGen vertex
	}
}

// A sky, so that something here draws one.
//
// The six faces are generated - see make_test_sky.py - and each carries its own
// colour plus a marker, because the question the bench asks about the sky is not
// "did anything draw" but "which face, which way up". A flat blue sky answers
// neither, and the sky is about to be moved onto a cubemap, which is a change to
// exactly those two things.
//
// skyParms takes the box prefix, then a cloud height, then an inner box. 512 is
// the height vanilla uses; "-" for the inner box means there is not one.
textures/df3/sky
{
	surfaceparm sky
	surfaceparm nolightmap
	surfaceparm noimpact
	skyParms textures/df3/sky 512 -
}

// The same box with a CLOUD LAYER on it, and the layer is the point.
//
// skyParms takes a cloud height between the two box names, and a sky shader with
// stages draws those stages on a dome at that height - R_BuildCloudData builds
// the geometry and the ordinary stage iterator draws it, so tcMod animates it
// like anything else. The engine has always been able to do this. Nothing in
// this fixture ever asked, so the whole path had never run: the sky above was a
// box and a box has no stages.
//
// It matters beyond the bench. Jedi Outcast ships twenty-three sky shaders and
// not one of them has a stage - which is the whole of "the sky in Outcast is
// dead". Jedi Academy has three.
//
// A SEPARATE MATERIAL rather than stages added to the one above: every other sky
// check in this bench is about which face is on screen and which way up, and a
// half-covering layer over all of them would answer those questions differently
// for no reason connected to what they ask.
textures/df3/skyclouds
{
	surfaceparm sky
	surfaceparm nolightmap
	surfaceparm noimpact
	skyParms textures/df3/sky 512 -
	{
		map textures/df3/clouds
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		// Both axes, and neither of them zero: a diagonal band scrolled along
		// its own direction produces a picture that does not change.
		tcMod scroll 0.06 0.025
	}
}

// The floor of the sky room, and the only reason it is a file rather than
// $whiteimage is its size: 4096 texels wide, which is past the 2048 the
// renderer used to clamp every texture to. Under the old ceiling the loader
// halved it on the way in and said nothing about it; imagelist is where the
// difference shows, and the run requires it.
//
// nopicmip so that a picmip setting cannot quietly halve it back under the old
// ceiling and turn the check into a check of nothing.
//
// White on purpose. It is the floor beneath the sky checks, and a texture that
// changed the picture would be testing two things at once.
textures/df3/wide
{
	nopicmip
	{
		map textures/df3/wide
	}
}

// The map's fog. Global rather than a brush: the generated map declares it with
// brushNum -1, which R_LoadFogs accepts without looking at any geometry.
//
// It is here because RB_FogPass had never run in a headless test - the generated
// map had no fogs, and the retail maps are not in this repository - so a second
// blended pass over every fogged surface, its shader permutation and its texture
// coordinate generation were all unexecuted.
//
// fogParms is the colour and the distance at which the fog becomes opaque. The
// colour is one nothing else in the fixture uses, so a fogged surface is
// recognisable from its colour alone.
textures/df3/fog
{
	surfaceparm fog
	surfaceparm nonsolid
	fogParms ( 0.9 0.1 0.9 ) 512
}

// The floor, lit by a lightmap and by nothing else.
//
// One stage, and it is the lightmap itself: what lands on the screen is the
// lightmap texel with whatever scaling the engine applies on the way, and
// nothing from a texture, a vertex colour or a light grid is mixed in to
// confuse the reading. That is what makes the map's brightness a number rather
// than an impression, and the numbers it gives are exact: with the fixture's
// page at 32, r_mapOverBrightBits 0, 1, 2 and 3 put 32, 64, 128 and 255 on the
// screen.
//
// It is used only by the lightmap lane, because the ordinary fixture's floor is
// white on purpose - a flat colour is what makes the pixel checks exact.
df3/lightmapped
{
	{
		map $lightmap
		rgbGen identity
	}
}

// The one material in this fixture whose colour depends on a normal.
//
// Every other shader here is rgbGen const, which is deliberate - a flat colour
// is what makes a pixel check say something exact - and the cost of it is that
// this bench could not see a lighting change at all. Not a normal, not a light,
// not a shading term. A weld of model normals was landed and measured against a
// number that turned out to be the noise floor of an animated character, and
// the reason no frame could settle it is this line missing.
//
// rgbGen lightingDiffuse asks the entity lighting for the colour, which comes
// from the light grid and from the normal at each vertex. The grid in this
// fixture is deliberately red, so a model under this shader is red and its
// SHADE varies across the surface - and the variation is the measurement.
//
// Single-sided, and that is a change. It used to say `cull none`, and so did
// every other material here that draws geometry, and between them they hid the
// fact that this whole fixture was built inside out: every generated model and
// the map's floor were wound the wrong way round, so their front faces pointed
// away from the camera. Nothing could see it, because nothing was culled.
//
// The floor is what gave it away - it is single-sided and it was simply never
// drawn, in any run, since the map generator was written. What was being
// checked instead was a white shape near the bottom of the frame that is not
// the floor.
//
// So the windings are fixed and the two-sidedness is gone with them. Keeping it
// would mean this stays unmeasurable, and it is not a detail: a tangent basis
// comes out of the winding and the texture coordinates together, so an inside
// out model has its handedness inverted, and this is the model the normal
// mapping work gets measured on.
//
// What this costs: the lane now depends on testmodel leaving the model facing
// the camera, which is what its default yaw does. If that ever changes, these
// two lanes go dark rather than wrong, and that is the message.
textures/df3/lit
{
	{
		map $whiteimage
		rgbGen lightingDiffuse
	}
}

// The two-frame model from make_test_md3.py, in a colour nothing else in the
// fixture uses. It has to be unmistakable: the check on it is that the square
// is somewhere else in the second frame, and a white square against a white
// floor cannot answer that.
//
// Single-sided for the reason written out above textures/df3/lit.
textures/df3/anim
{
	{
		map $whiteimage
		rgbGen const ( 0.0 1.0 1.0 )
	}
}

// A material with a normal map on it, which this fixture had none of.
//
// That absence was not cosmetic. A shader permutation is generated from what a
// material asks for, so with no normalMap anywhere the permutation that reads
// the normal map, the physical map and the lighting environment - descriptor
// set five - was never generated, and the code that has to bind set five was
// never run. It was wrong: the DrawItem path in tr_backend.cpp bound sets zero
// to four and pushed nothing into five, so any mesh drawn that way with a
// normal map ran a pipeline that reads an unbound set. On lavapipe that is a
// segmentation fault in a rasteriser worker; on hardware it is undefined.
//
// It took a retail model with real maps to produce the first such draw. This
// material is what lets the bench produce one without any retail data at all.
//
// The maps are flat - see make_test_material.py for why - so this does not
// measure shading. It measures that the draw happens, which is the thing that
// was not happening.
//
// rgbGen lightingDiffuse rather than a constant, because a material that takes
// no light does not go down the physically-based path at all.
// The material a normal map is GENERATED for, which is the point: it names an
// albedo and nothing else.
//
// r_genNormalMaps computes a normal map from the albedo's brightness slope for
// any stage that has no normal map of its own, and no material in this fixture
// was in that position - df3/pbr_body below names one, and everything else is
// rgbGen const, which the physical path does not touch at all. So the whole
// compute path had never run here.
//
// lightingDiffuse because a normal map only shows in a frame when something is
// lit by a direction: under a constant colour the generated map is computed,
// uploaded, sampled and invisible.
df3/genn
{
	{
		map textures/df3/df3_bumpy
		rgbGen lightingDiffuse
	}
}

// AN ALBEDO AND NOTHING ELSE, so the renderer goes looking beside it.
//
// This material names no normal map, and a file called df3_sfx_n.tga sits next
// to df3_sfx.tga. FindStagePhysicalMaps strips the extension off the albedo's
// name, appends each suffix it knows in turn, and takes the first that loads -
// which is the only way to give a surface a normal map without owning its
// shader, and therefore the only way to put detail on a retail map without
// touching the map or its materials.
//
// It had never run here. Every other material in this fixture names its normal
// map outright, and the search is skipped when one is already set.
df3/suffix
{
	{
		map textures/df3/df3_sfx
		rgbGen lightingDiffuse
	}
}

df3/pbr_body
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		rmoMap textures/df3/df3_flat_rmo
		rgbGen lightingDiffuse
	}
}

// The menu model, lit rather than painted.
//
// Every other material in this fixture that draws a model is rgbGen const,
// which is what makes the pixel checks exact - and it is also why the bench
// could not see the thing a player sees first. A model in a menu is not lit by
// the world: R_SetupEntityLighting takes the RDF_NOWORLDMODEL branch, where the
// light is two fixed numbers rather than the light grid, and nothing in this
// fixture had ever gone down that branch and landed on the screen.
//
// White albedo on purpose. `map $whiteimage` with rgbGen lightingDiffuse puts
// the LIGHT VALUE itself on the screen - albedo one, so the pixel is the sum
// the shader computed - which turns "the menu looks blown out" into a
// histogram. See tga_grey_levels.py for what is done with it.
df3/menu_lit
{
	{
		map $whiteimage
		rgbGen lightingDiffuse
	}
}

// The player character's skin, in a colour nothing else here is.
//
// It used to be df3/smoke, which is white - and so is almost everything else in
// this fixture, so a model drawn with the WRONG skin looked exactly like a
// model drawn with the right one. That matters because of a defect this bench
// could not see: G_SetSkin hands G2API_SetSkin a configstring index where the
// renderer expects a skin handle (tr_ghoul2.cpp reads mCustomSkin through
// R_GetSkinByHandle), and the two agree only while their counters happen to.
//
// Green here and red in the alternate skin, so "the wrong skin" is a colour and
// not a shrug.
df3/skin_body
{
	{
		map $whiteimage
		rgbGen const ( 0.0 1.0 0.0 )
	}
}

df3/skin_body_alt
{
	{
		map $whiteimage
		rgbGen const ( 1.0 0.0 0.0 )
	}
}

// What the .glm itself names on its one surface, and a third colour on purpose.
//
// With this blue, the default skin green and the alternate skin red, one
// screenshot answers a three-way question instead of a yes/no: blue means the
// skin was never applied, green means it was applied correctly, and red or
// anything else means a skin was applied and it was the wrong one. The fixture
// used to have the model, the skin and half the world all drawn in white, so
// none of those three could be told from the others.
df3/glm_baked
{
	{
		map $whiteimage
		rgbGen const ( 0.0 0.0 1.0 )
	}
}

// Transparency, and the four materials that make it a number.
//
// Blending had never been measured here. The fixture draws opaque squares and
// one fogged pass, so blendFunc, its pipeline state and the order surfaces are
// drawn in were all exercised only by whatever the interface happens to do -
// which is 2D, unsorted, and says nothing about a translucent surface in a
// world.
//
// The arrangement is a backdrop of a known colour with three small squares in
// front of it at different heights, so each composite is independent and each
// is arithmetic rather than an impression. What each one should be is written
// beside it; what it MEASURES is in smoke_headless.sh, because the byte a
// constant colour turns into is the engine's business and is read off the
// screen rather than assumed.
//
// Nothing here is two-sided and nothing moves: the squares are built with
// --flat, one frame and no shift, because a blend result is only exact if both
// surfaces are in the same place in every frame.

// The thing behind. Opaque, mid grey, and large enough that all three squares
// in front of it are inside it on screen - which is the whole point: a
// translucent surface blended against the sky or the floor would be measuring
// where it is rather than how it blends.
df3/trans_backdrop
{
	{
		map $whiteimage
		rgbGen const ( 0.4 0.4 0.4 )
	}
}

// dst + src. Over the backdrop this is grey plus a quarter, and it is the one
// of the three that can saturate - which is why the backdrop is a half and not
// more.
df3/trans_add
{
	{
		map $whiteimage
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 0.25 0.25 0.25 )
	}
}

// src * a + dst * (1 - a). White at a quarter alpha over the backdrop.
//
// alphaGen const rather than an alpha channel, because $whiteimage has an
// alpha of one and a blend that always reads one is not a blend.
df3/trans_blend
{
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen const ( 1.0 1.0 1.0 )
		alphaGen const 0.25
	}
}

// dst * src, which is the one that cannot brighten anything. Half of the
// backdrop.
df3/trans_filter
{
	{
		map $whiteimage
		blendFunc GL_DST_COLOR GL_ZERO
		rgbGen const ( 0.5 0.5 0.5 )
	}
}

// Texture coordinates, and the six keywords that move them.
//
// Not one tcMod had ever executed on this bench, and the reason is the same
// shape as every other blind spot here: every texture the fixture draws is
// FLAT. Moving texture coordinates across a flat colour changes nothing, so a
// fixture made of flat textures cannot see a tcMod whatever it does.
//
// So these five draw a texture with an edge in it - half black, half one
// colour, split down the middle in u; see write_half_tga in
// make_test_material.py. The count of that colour on the square is then a
// number that moves when the coordinates move.
//
// One colour per material, so a count of a colour is a count of a square and no
// mask is needed. What each one is checked against is in smoke_headless.sh, and
// the shape of it matters: the reference square below is the NOISE FLOOR. It
// has no tcMod at all, so if its count changes between the two shots then the
// whole frame is moving and none of the other numbers mean anything. This
// project has twice announced an effect that turned out to be its own noise,
// and this is what that lesson looks like built into a fixture.

// No tcMod. The control, and the thing the static mods are compared against.
df3/tc_ref
{
	{
		map textures/df3/df3_tc_ref
	}
}

// Along u, which is the axis the texture is split on. A scroll along v would
// move the count not at all - a distinction this lane can make and a flat
// texture could not.
//
// Every rate in this block is SLOW, and that is the whole lesson of building
// this lane.
//
// A tcMod is periodic and the lane samples it at three moments. Picking a rate
// and hoping the sampling interval does not divide its period does not work,
// and it does not work in the most confusing possible way: the same scroll
// measured a hundred pixels of movement in one run and one pixel in the next,
// at the same rate, on the same binary. The engine's clock does not advance in
// step with the frame counter, so the interval is not the same interval twice.
//
// What does work is making the PERIOD long compared with the whole sampling
// window. At 0.05 per second the scroll takes twenty seconds to come back to
// itself and the window is three or four, so it can only move in one direction
// while the lane is watching. Same for the stretch at 0.07 hertz. The rotation
// at 37 degrees a second takes ten seconds round and gets the same treatment.
df3/tc_scroll
{
	{
		map textures/df3/df3_tc_scroll
		tcMod scroll 0.05 0
	}
}

df3/tc_rotate
{
	{
		map textures/df3/df3_tc_rotate
		tcMod rotate 12
	}
}

df3/tc_stretch
{
	{
		map textures/df3/df3_tc_stretch
		tcMod stretch sin 1 0.5 0 0.07
	}
}

// The one that does not animate. It is here because a static mod fails
// differently from a moving one: nothing about it changes over time, so the
// only way to see it is to compare it against the reference square in the SAME
// frame. Two texels across instead of one, so half as much colour.
df3/tc_scale
{
	{
		map textures/df3/df3_tc_scale
		tcMod scale 2 2
	}
}

// Geometry that moves, and the four keywords that move it.
//
// deformVertexes had never run here either, and for a different reason from
// tcMod: nothing in this fixture asked for one. The keywords are parsed, the
// permutations exist, and no material named a single one - so RB_DeformTessGeometry
// and every branch inside it went unexecuted, in a renderer where a deform is
// what makes a flag flap, a plant sway and a force effect bulge.
//
// Flat colours here rather than textures, because a deform moves VERTICES: what
// changes is the shape on screen, so a count of the colour and where its centre
// is are the two things worth measuring. One colour per material for the same
// reason as the texture-coordinate block, and none of them red-dominant for the
// same reason again.
//
// Slow, and every rate here is chosen the same way the tcMod rates were: the
// period is long compared with the whole sampling window, so the deform can only
// move one way while the lane is watching.
//
// The constants are fifths and not halves, and that is not a style. rgbGen const
// multiplies by 255 and truncates, so 0.5 is 127 and not 128 - the first run of
// this lane asked for three colours that were each one off what the engine put
// on the screen, found none of them, and reported three squares as not drawn.
// 0.4 is 102 exactly, 0.8 is 204 exactly, 1.0 is 255 exactly.

// No deform. The noise floor, and it is the same argument as the other control:
// if this square moves or changes size, the frame is drifting and none of the
// three below means anything.
df3/df_ref
{
	{
		map $whiteimage
		rgbGen const ( 0.0 1.0 0.4 )
	}
}

// Vertices pushed along their normals by a wave across the surface. The square
// stops being flat, so its outline on screen changes size.
df3/df_wave
{
	deformVertexes wave 100 sin 0 12 0 0.06
	{
		map $whiteimage
		rgbGen const ( 0.0 0.4 1.0 )
	}
}

// The whole surface translated, rigidly. Its pixel count is the same number
// wherever it goes, which is why this one is measured by where its centre is
// rather than by how much of it there is.
df3/df_move
{
	deformVertexes move 0 0 24 sin 0 1 0 0.07
	{
		map $whiteimage
		rgbGen const ( 0.4 0.0 1.0 )
	}
}

// A bulge, which is a wave along the texture's s axis rather than across the
// surface. Width, height, speed.
//
// This square is NOT DRAWN on the vertex-buffer path, and that is the open
// defect this lane reports every run. Four probes in the shader found where it
// lives, and the order of them matters because the first two were misleading:
//
//   return pos                                   drawn, 2016 px
//   return pos + normal * 4.0                    drawn, 2464 px
//   return pos + normal * scale(.., 0.0, ..) * 4 drawn AND animating, spread 392
//   return pos + normal * st.x * 4.0             NOT DRAWN
//
// So it is in_tex_coord0 in the VERTEX shader on this path, and it is not a
// value, it is a poison: the arithmetic comes out non-finite and the triangle
// is discarded. The last probe is what says so on its own.
//
// Why setting the height or the width to zero in this file did not narrow it
// down, which cost two runs: NaN times zero is NaN. A literal 0.0 in the shader
// removes the term; a zero uniform multiplied by a poisoned attribute does not.
// The same trap twice, and it is worth remembering as a shape - a deliberate
// zero is only a control if it removes the operand rather than scaling it.
//
// Next: the deform branch is the only place gen_vert reads in_tex_coord0 under
// USE_VBO_MDV, so the vertex input state of that permutation is where to look.
// The validation layer says nothing, so the attribute is bound - it is the data
// that is wrong.
df3/df_bulge
{
	deformVertexes bulge 1 4 0.1
	{
		map $whiteimage
		rgbGen const ( 0.0 0.8 0.4 )
	}
}

// The physical map, written six ways.
//
// A physically-based material carries roughness, metalness and occlusion, and
// the industry never agreed which channel holds which - so this renderer takes
// six spellings and turns them all into one order with a Vulkan image view
// swizzle (textureMapTypes[] in vk_local.h). One material asked for one of
// them, rmoMap, and the other five had never been used at all: no fixture asset
// named them, so the swizzle each one installs was never applied to a texel.
//
// Each square carries a DIFFERENT roughness, and the lane reads them off the
// roughness debug view rather than off the shaded picture. Two reasons, and the
// second is the important one:
//
//   the debug view is the value itself, so the check is an equality against a
//   byte the arithmetic predicts rather than against a shade of grey somebody
//   picked;
//
//   and the shaded picture cannot be used at all right now, because a
//   physically-based WORLD surface comes out black on this renderer. That is a
//   separate open defect and it is written up at stage_smokephys in
//   tools/ci/local.sh. Reading the texture rather than the lighting is what
//   lets the packings be checked while it stands.
//
// Six different values also removes the need for a control square. Six exact
// numbers cannot come out right by accident, and a renderer ignoring the
// texture would collapse all six onto one level.
//
// White albedo and a flat normal map: the physical texture is the only thing
// that differs between these six.

df3/ph_rmo
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		rmoMap textures/df3/df3_phys_rmo
		rgbGen lightingDiffuse
	}
}

df3/ph_rmos
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		rmosMap textures/df3/df3_phys_rmos
		rgbGen lightingDiffuse
	}
}

df3/ph_moxr
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		moxrMap textures/df3/df3_phys_moxr
		rgbGen lightingDiffuse
	}
}

df3/ph_mosr
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		mosrMap textures/df3/df3_phys_mosr
		rgbGen lightingDiffuse
	}
}

df3/ph_orm
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		ormMap textures/df3/df3_phys_orm
		rgbGen lightingDiffuse
	}
}

df3/ph_orms
{
	{
		map $whiteimage
		normalMap textures/df3/df3_flat_n
		ormsMap textures/df3/df3_phys_orms
		rgbGen lightingDiffuse
	}
}

// Water, as a retail map would write it - and the reason both halves are here.
//
// `surfaceparm water` is what the RENDERER reads: it sets shader->contentFlags
// (tr_shader.cpp:373), and that is how a surface is known to be water at draw
// time. The BSP shader lump has a contents field of its own with the same name,
// which the collision model reads instead; the map generator writes that one.
// A fixture that set only one of the two would look like a water lane and test
// half of one.
//
// `nonsolid` because a water volume is not solid, and `trans` because it is
// see-through - both of these are what a real water shader carries, and the
// clearSolid mask in infoParms means the order matters: water clears solid, and
// declaring solid again afterwards would put it back.
//
// The stage itself is the OLD path, deliberately: one flat blue at half alpha,
// which is exactly the "painted plane" the whole water item exists to replace.
// It is the A side of every A/B this fixture will be asked for, so it must stay
// dull.
df3/water
{
	surfaceparm water
	surfaceparm nonsolid
	surfaceparm trans
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen const ( 0.0 0.2 0.6 )
		alphaGen const 0.5
	}
}

// The same water written the way RETAIL writes it: several stages, of which
// only one is the water.
//
// This material exists because of a defect that survived the whole water item.
// The liquid path ran on stage zero, on the reasoning that a later stage draws
// something ON the water. Across every liquid material shipped with both games -
// 55 in Academy, 21 in Outcast - there is not one of those. Forty-two of
// Academy's have two stages or more, and the later ones are the water itself,
// split into passes because in 2002 that was the only way to write it. So the
// finished water was drawn and then covered up on every retail map, and every
// picture in this file agreed that it worked, because this fixture had exactly
// one stage.
//
// The shape is textures/common/water2_water's, with the images replaced by flat
// colours so the arithmetic is nameable:
//
//   a modulation over what is behind - retail multiplies by a fake caustic;
//   the water, identical to df3/water's only stage;
//   an additive overlay - retail adds textures/common/stars.
//
// The overlay is FULL WHITE additive, and that is the measurement. With the
// liquid path off, every pixel of the pool saturates to 255 whatever is under
// it; with it on and the extra stages dropped, the pool is the water again and
// the box is full of intermediate values. One box, two frames, and the number
// that separates them is not a tolerance, it is saturation.
df3/water_layers
{
	surfaceparm water
	surfaceparm nonsolid
	surfaceparm trans
	{
		map $whiteimage
		blendFunc GL_DST_COLOR GL_ZERO
		rgbGen const ( 1.0 0.0 0.0 )
	}
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen const ( 0.0 0.2 0.6 )
		alphaGen const 0.5
	}
	{
		map $whiteimage
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 1.0 1.0 1.0 )
	}
}

// Water that FALLS, shaped the way retail shapes one.
//
// textures/yavin/waterfall is four stages of one texture scrolling downward at
// four different speeds, surfaceparm slick, cull twosided - and NO water
// contents anywhere. That last part is why a waterfall never reached the liquid
// path at all: every classifier in the renderer keys off contents, and retail
// gives a fall none. Nothing in the data separates it from a wet floor either -
// q3map_material Water is on both, and on textures/common/caustic00 and
// textures/common/dark_yellow_dust, which are neither - so it is said outright.
//
// df3Liquid fall IS the recognition, and this fixture uses it the same way the
// shipped override file uses it on retail's own material names.
//
// The stages are retail's shape rather than retail's content: two of them, one
// blended and one additive, both scrolling. They are what draws with r_liquids
// 0, and what the liquid path replaces with r_liquids 1.
df3/waterfall
{
	surfaceparm slick
	surfaceparm nonsolid
	surfaceparm trans
	df3Liquid fall
	cull twosided
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen const ( 0.10 0.30 0.50 )
		alphaGen const 0.8
		tcMod scroll 0 -1
	}
	{
		map $whiteimage
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 0.05 0.05 0.05 )
		tcMod scroll 0 -0.25
	}
}

// THE SAME FALL, marked the way retail actually marks the one on yavin1.
//
// textures/common/Water_Yavin2 is the sheet the user was looking at, and it
// carries surfaceparm water like any pool - three stages, cull twosided, and
// water contents. So it was already a liquid and was still wrong, because a
// vertical sheet was being shaded by a path that assumes a body of water seen
// from above. Nobody has to say "this one falls": the surface is steep and the
// renderer can see that.
//
// This material exists because the lane next door could not. Its fixture wears
// df3Liquid fall, so killing the geometric half of the test left the lane green
// - measured, by mutation - and the half that fixes retail was covered by
// nothing. Same geometry, no keyword, water contents instead.
df3/water_steep
{
	surfaceparm water
	surfaceparm nonsolid
	surfaceparm trans
	cull twosided
	{
		map $whiteimage
		blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA
		rgbGen const ( 0.10 0.30 0.50 )
		alphaGen const 0.8
		tcMod scroll 0 -1
	}
	{
		map $whiteimage
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 0.05 0.05 0.05 )
		tcMod scroll 0 -0.25
	}
}

// The bottom of the pool, and it exists because a flat floor cannot show
// refraction.
//
// Bending where a sample is taken from lands on the same colour when everything
// around it is that colour, so a featureless bottom gives a picture that is
// identical whether the bend happened or not. That is the fixture sharing the
// defect with the thing it is supposed to measure, and this bench has paid for
// that lesson often enough to spot it in advance for once.
//
// Bands, so there is an edge in every direction the sample can move.
df3/pool_floor
{
	{
		map textures/df3/df3_pool_floor
		rgbGen identity
	}
}

// A WALL, for a reflection to have something to be of.
//
// The room this fixture builds has a floor, a pool and open space, and that is
// right for every water lane but one: a screen-space reflection can only find
// what was DRAWN, and a ray leaving a horizontal surface leaves into nothing.
// Measured before this existed - the march ran its full length or left the frame
// on every fragment of the pool, and turning it on changed nought pixels.
//
// The geometry comes out of the fixture's sky slot, which builds four vertical
// quads around the room: whether they are sky is decided by surfaceparm and not
// by the BSP, so this material on that geometry is four solid walls.
df3/wall
{
	{
		map textures/df3/df3_wall
		rgbGen identity
	}
}

// A hand-built light beam, of the kind retail maps carry as geometry.
//
// Six things have to be true at once for the renderer to recognise one, and
// every one of them is here on purpose - see R_IsFakeLightVolume in
// tr_shader.cpp, which is where the six are explained and where the count over
// the retail material set is recorded. Take any one away and this stops being a
// light volume, which is what makes it worth writing out rather than reducing
// to a keyword.
//
// It is additive, so it can only add light; it has no lightmap stage, so the
// world is not lighting it; its image is CLAMPED, so its gradient runs once
// from the source rather than tiling - which is the line between a beam and a
// glowing strip on a wall; and nothing can collide with it, mark it or explode
// against it.
//
// The colour is arithmetic and dull on purpose. rgbGen const multiplies by 255
// and throws the fraction away, so 0.55 is 140 - and 140 added to the dark band
// of the floor below, which is 16, is 156. Over the white bands it saturates
// and says nothing, which is why the floor has bands at all.
df3/beam
{
	surfaceparm nonsolid
	surfaceparm nomarks
	surfaceparm noimpact
	surfaceparm trans
	q3map_nolightmap
	{
		clampmap textures/df3/df3_beam
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 0.55 0.55 0.15 )
	}
}

// The floor under it: banded, because additive light on white is white either
// way and there has to be somewhere dark for the beam to be measured against.
df3/beam_floor
{
	{
		map textures/df3/df3_beam_floor
		rgbGen identity
	}
}

// A floor with nothing on it, for the shadow lane.
//
// Flat white and a FILE, which is the whole trick: FindLightingStage skips a
// stage whose image is $whiteimage, so the obvious way to write a plain white
// floor produces a surface no dynamic light will ever touch. textures/df3/df3_beam
// is a flat white targa, so it is the same colour and a different answer.
//
// Plain rather than banded, unlike df3/beam_floor, because a shadow is measured
// as the mean of a box and a box on a striped floor averages the stripes. The
// beam lane needs the stripes to see an additive beam; this one needs them gone.
//
// And DARK, which is the part that took a picture to work out. The per-pixel
// light path ADDS to what the base pass already drew, so on a floor that is
// already white a shadow subtracts nothing and the frame with working shadows is
// the frame without them, to the byte. rgbGen dims the base pass without
// touching the image, and the image is what matters: the light stage samples the
// texture directly and never looks at rgbGen, so the light stays at full
// strength while the floor under it is nearly black.
df3/lit_floor
{
	{
		map textures/df3/df3_beam
		rgbGen const ( 0.12 0.12 0.12 )
	}
}

// The canopy: something between a light and the floor.
//
// A real image and not $whiteimage, and that is the whole reason it looks like
// this. FindLightingStage skips a stage whose image is the white image - by
// design, because a white image carries no detail to light - so a material
// written the obvious way gets lightingStage -1, never enters a dynamic light's
// surface list, and is therefore never drawn into the shadow map. It would hang
// there in the picture and cast nothing, which is the most confusing possible
// way for this to fail.
//
// Opaque and one stage: a caster is measured by the depth it writes, and every
// extra stage is another way for that depth to end up somewhere else.
df3/canopy
{
	{
		map textures/df3/df3_beam
		rgbGen const ( 0.12 0.12 0.12 )
	}
}

// THE ONE ALPHA-TESTED SURFACE IN THIS FIXTURE.
//
// Not one material here or in the shipped assets said alphaFunc before this one
// - grepped, zero hits in the whole tree - so frag_spec_data.alpha_test_func was
// zero for every pipeline this bench has ever built, the shader permutation that
// discards a fragment on its alpha had never been compiled, and nothing that
// depends on it could be measured. In the retail games that permutation is
// grates, fences, foliage, ladders and half the glass.
//
// GE128 rather than GT0 because it is the one the renderer maps to a threshold
// of 0.5 - see GLS_ATEST_GE_80 in vk_pipelines.cpp - and a threshold in the
// middle is the one a magnified texture crosses cleanly.
//
// One stage and opaque: what is being asked is where the cut falls, and every
// extra stage is another way for the answer to come from somewhere else.
df3/alphacut
{
	{
		map textures/df3/df3_alphacut
		alphaFunc GE128
		rgbGen identity
	}
}

// THE BLADE, in three colours nothing else in the fixture paints.
//
// A lightsabre is drawn as two ref entities and no geometry of our own: a glow,
// which is its own ref type because it is many sprites, and a line for the hot
// core. Both take a shader, and the shipped ones live in the retail assets -
// which is exactly why they are here: a lane that depended on them would be a
// lane that only runs on a machine with the game installed.
//
// Opaque and flat, because what is being asked is "is a blade there and is it
// the colour the document said". A blend would make that a question about the
// background as well.
gfx/effects/sabers/green_glow
{
	{
		map $whiteimage
		rgbGen const ( 0.0 1.0 0.0 )
	}
}

gfx/effects/sabers/green_line
{
	{
		map $whiteimage
		rgbGen const ( 0.0 1.0 0.0 )
	}
}

gfx/effects/sabers/red_glow
{
	{
		map $whiteimage
		rgbGen const ( 1.0 0.0 0.0 )
	}
}

gfx/effects/sabers/red_line
{
	{
		map $whiteimage
		rgbGen const ( 1.0 0.0 0.0 )
	}
}

// A THIRD BLADE COLOUR, and it exists because two elements in one picture
// cannot share one. The checks ask "is every pixel of this colour inside this
// box", which is the only form that catches a blade drawn somewhere other than
// its element - and two red blades in one frame make one bounding box that is
// inside neither. Purple because nothing else in the fixture paints it: the
// models themselves are blue.
gfx/effects/sabers/purple_glow
{
	{
		map $whiteimage
		rgbGen const ( 1.0 0.0 1.0 )
	}
}

gfx/effects/sabers/purple_line
{
	{
		map $whiteimage
		rgbGen const ( 1.0 0.0 1.0 )
	}
}

// RG-14. The vertex colour of a model, which was black.
//
// vk_compute_colors turns every rgbGen and alphaGen into a pair of numbers -
// baseColor and vertColor - and the shader evaluates
// vertColor * <vertex colour> + baseColor. On the VBO model path there is no
// vertex-colour attribute at all, because no model format here carries one, so
// the shader has to supply the missing factor itself. It supplied ZERO, and
// every gen whose answer lives entirely in vertColor came out black or with an
// alpha of nought.
//
// Five squares in front of a backdrop, four of them measuring one gen each.
// Every level below is arithmetic and is asserted in smoke_headless.sh; what
// makes the set a check rather than a picture is that the four move in
// DIFFERENT DIRECTIONS when the factor is wrong:
//
//                       vertex colour 1        vertex colour 0
//   vc_ident   const     229                    229    (unchanged - control)
//   vc_vertex  vertex    191                      0    (goes dark)
//   vc_oneminus 1-vertex  51                    255    (goes BRIGHT)
//   vc_alpha   alphaGen   178                     89    (vanishes: backdrop)
//
// so no single mistake - everything black, everything white, nothing drawn -
// can satisfy them all. The control is there because a frame with no model in
// it would otherwise answer three of the four "correctly" by being absent.
//
// --flat squares, one frame, no shift: a composite is only an exact number if
// both surfaces are in the same place in every frame.

// The thing behind, and the level vc_alpha falls back to when its alpha is
// zero. Opaque, and large enough that all four squares are inside it on screen.
df3/vc_back
{
	{
		map $whiteimage
		rgbGen const ( 0.35 0.35 0.35 )
	}
}

// The control. CGEN_CONST puts its answer in baseColor and nothing in
// vertColor, so this square is the one thing here that the defect cannot move -
// which is exactly what makes it worth having. It says the model was drawn, the
// camera is pointing at it, and CalcColor ran.
df3/vc_ident
{
	{
		map $whiteimage
		rgbGen const ( 0.9 0.9 0.9 )
	}
}

// rgbGen vertex: baseColor 0, vertColor identityLight. Scaled by
// 1 << overbrightBits it is exactly one, so the first stage is white and the
// second stage takes three quarters of it.
//
// The second stage exists so that the answer is not 255. A square at the top of
// the range cannot be told from a square that saturated for some other reason,
// and this file already has white in it.
df3/vc_vertex
{
	{
		map $whiteimage
		rgbGen vertex
	}
	{
		map $whiteimage
		blendFunc GL_DST_COLOR GL_ZERO
		rgbGen const ( 0.75 0.75 0.75 )
	}
}

// rgbGen oneMinusVertex: baseColor identityLight, vertColor -identityLight. One
// minus one is nought, so the first stage is BLACK when the factor is right and
// white when it is wrong - the opposite direction to the square above.
//
// The additive second stage exists because tga_grey_levels.py drops pure black
// with the frame's own margins, so a square whose correct answer is zero could
// not be counted. A fifth of full light lifts it to a level that can be.
df3/vc_oneminus
{
	{
		map $whiteimage
		rgbGen oneMinusVertex
	}
	{
		map $whiteimage
		blendFunc GL_ONE GL_ONE
		rgbGen const ( 0.2 0.2 0.2 )
	}
}

// alphaGen vertex under an alphaFunc, which is the shape the defect was
// reported in: baseColor.a 0, vertColor.a 1, so the alpha is nought and GE128
// discards every fragment of the surface. The model does not go dark, it goes
// AWAY, and what the check sees in its place is the backdrop.
//
// The colour is a const so that only the alpha is on trial here.
df3/vc_alpha
{
	{
		map $whiteimage
		alphaFunc GE128
		rgbGen const ( 0.7 0.7 0.7 )
		alphaGen vertex
	}
}
