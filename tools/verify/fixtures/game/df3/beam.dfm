@version 2
@kind dfm
material {
  surface: nonsolid, nomarks, noimpact, trans
  bake: nolightmap
  stage0 {
    clampmap: textures/df3/df3_beam
    blend: one one
    rgb: const, (0.55, 0.55, 0.15)
  }
}
