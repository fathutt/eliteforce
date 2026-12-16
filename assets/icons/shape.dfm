@version 2
@kind dfm
# Signed-distance-field icon sheet built by tools/iconsgen/icons.py.
material {
  nomip: yes
  nopicmip: yes
  distance_field: yes
  stage0 {
    map: icons/shape
    blend: src_alpha one_minus_src_alpha
    rgb: vertex
    alpha: vertex
  }
}
