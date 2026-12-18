@version 2
@kind dfm
material {
  surface: sky, nolightmap, noimpact
  sky: textures/df3/sky 512 -
  stage0 {
    map: textures/df3/clouds
    blend: src_alpha one_minus_src_alpha
    tcmod: scroll 0.06 0.025
  }
}
