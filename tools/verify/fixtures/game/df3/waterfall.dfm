@version 2
@kind dfm
material {
  surface: slick, nonsolid, trans
  df3liquid: fall
  cull: none
  stage0 {
    map: $whiteimage
    blend: src_alpha one_minus_src_alpha
    rgb: const, (0.10, 0.30, 0.50)
    alpha: const 0.8
    tcmod: scroll 0 -1
  }
  stage1 {
    map: $whiteimage
    blend: one one
    rgb: const, (0.05, 0.05, 0.05)
    tcmod: scroll 0 -0.25
  }
}
