@version 2
@kind dfm
material {
  stage0 {
    map: $whiteimage
    rgb: vertex
  }
  stage1 {
    map: $whiteimage
    blend: dst_color zero
    rgb: const, (0.75, 0.75, 0.75)
  }
}
