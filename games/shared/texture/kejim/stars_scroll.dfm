@version 2
@kind dfm
# Space starfield backdrop behind cockpit canopies (SKY-07).
material {
  bake: nolightmap
  surface: nolightmap
  backdrop_cube: texture/stars
  stage0 {
    map: textures/kejim/stars_scroll
    blend: one zero
  }
}
