@version 2
@kind dfm
# Outdoor sky for kejim_post: desert2 skybox plus drifting cloud dome.
material {
  surface: sky, noimpact, nomarks, metalsteps
  notc: yes
  bake: nolightmap
  sky: textures/skies/desert2 512 -
  stage0 {
    map: texture/skies/clouds_kejim
    blend: src_alpha one_minus_src_alpha
    tcmod: scroll 0.006 0.0016
  }
}
