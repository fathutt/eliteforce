@version 2
@kind dfm
material {
  surface: water, nonsolid, trans
  stage0 {
    map: $whiteimage
    blend: src_alpha one_minus_src_alpha
    rgb: const, (0.0, 0.2, 0.6)
    alpha: const 0.5
  }
}
