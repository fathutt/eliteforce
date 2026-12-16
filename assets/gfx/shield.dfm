@version 2
@kind dfm
# Personal shield refraction shell (drawn with RF_DISTORTION on character silhouette).
material {
  cull: none
  stage0 {
    map: $whiteimage
    blend: src_alpha one_minus_src_alpha
    rgb: entity
    alpha: entity
  }
}
