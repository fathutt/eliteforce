@version 1
@kind dfm
# Personal shield refraction shell (drawn with RF_DISTORTION on character silhouette).
cull none
stage
  map $whiteimage
  blend src_alpha one_minus_src_alpha
  rgb entity
  alpha entity
end
