@version 2
@kind dfm
material {
  surface: water, nonsolid, trans
  stage0 {
    map: $whiteimage
    blend: dst_color zero
    rgb: const, (1.0, 0.0, 0.0)
  }
  stage1 {
    map: $whiteimage
    blend: src_alpha one_minus_src_alpha
    rgb: const, (0.0, 0.2, 0.6)
    alpha: const 0.5
  }
  stage2 {
    map: $whiteimage
    blend: one one
    rgb: const, (1.0, 1.0, 1.0)
  }
}
