@version 1
@kind dfm
# Outdoor sky for kejim_post: desert2 skybox plus drifting cloud dome.
surface sky
surface noimpact
surface nomarks
surface metalsteps
notc
bake nolightmap
sky textures/skies/desert2 512 -
stage
  map texture/skies/clouds_kejim
  blend src_alpha one_minus_src_alpha
  tcmod scroll 0.006 0.0016
end
