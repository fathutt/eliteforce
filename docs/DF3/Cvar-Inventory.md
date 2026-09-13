# Все настройки движка, по категориям

**Сгенерировано `tools/audit/cvar_inventory.py`. Руками не править — перегенерировать.**

Входные данные для экрана настроек и для макетов. **470 настроек**, из них
**225 говорят, что они делают** — было 82.

## Как читать

| пометка | что значит |
|---|---|
| `at once` | применяется сразу, без перезапуска |
| `restart` | латченая: нужен `vid_restart` |
| `saved` | `CVAR_ARCHIVE`, переживает перезапуск |
| `cheat` | `CVAR_CHEAT`, на экране настроек ей не место |
| **`NOTHING READS IT`** | за именем не стоит ничего |

**`NOTHING READS IT` — это утверждение, а два других не совсем.** «Читается»
значит «значение доходит до кода», а не «код делает что-то полезное». Работает
ли настройка — вопрос к стенду, по одному лейну за раз.

## Откуда взялись описания

Не выдуманы. Пять агентов параллельно прочитали, **где каждый cvar читается**, и
написали строку из того, что там происходит; где определить не удалось, велено
было писать `UNCLEAR`, а не догадываться. Неверное описание хуже отсутствующего —
отсутствующее хотя бы отправляет читать код.

Пустые ячейки — это честное «пока не знаем», а не «не дошли руки».

## Что нашлось по дороге

**Мёртвых настроек больше, чем показывала автоматическая проверка.** Она считает
«есть упоминание переменной»; чтение кода дошло до того, что упоминание бывает
внутри ветки, которая не исполняется:

- **шесть настроек ветра** (`r_windSpeed`, `r_windAngle`, `r_windGust`,
  `r_windPointForce/X/Y`, `r_windDampFactor`) читаются в CPU-пути поверхностных
  спрайтов, который у нас не исполняется. Прямо к §23 бэклога;
- `r_surfaceWeather` читается, но погодным стадиям спрайтов всё равно ставится
  плотность 0;
- `r_allowExtensions` только копируется в зеркало старого меню и обратно;
- `r_autoMap` и `r_autoMapDisable` — каркас вайрфреймовой миникарты, функцию
  инициализации не зовёт никто;
- `g_noFootSlideRunScale` читается, но каждая ветка перезаписывает значение до
  использования — настройка есть, эффекта нет;
- `g_navSafetyChecks`, `ui_disableWeaponSway`, `ui_prisonerobj_mintotal` не
  читаются нигде.

**И одна структурная вещь.** Контракт движок↔игра (`code/api/g_public.h`) не имел
места под описание вовсе:

```c
cvar_t *(*cvar)( const char *var_name, const char *value, int flags );
```

Поэтому все 108 игровых настроек были недокументированы **не по недосмотру**:
регистрация физически не могла нести описание. Комментарий рядом с шимом на
стороне движка прямо утверждал, что игровому коду описания не нужны. Суждение о
том, что кому-то не нужно, записанное в сигнатуру, перестаёт быть суждением и
становится фактом о том, чего никто не может.

Параметр добавлен, 132 места вызова обновлены.

## Категории

Шесть, а не четыре, и две лишние — честные.

**`state`** — не настройки вообще: `mapname`, `nextmap`, `tiers_complete`.
Значения, которые движок переносит из одного места в другое; cvar-ами они стали
потому, что это единственный глобальный объект в этом движке. На экране их быть
не должно никогда.

**`system`** — файловая система, сеть, память, журналы. Игроку не показывается.

---

## video - 222

*33 of them are cheats and belong on no screen.*

### display (26)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_hudLayout` | `2` | at once | where the head-up display's layout comes from: 0 the old menu system, 1 the new reader, 2 the new reader checked against the old one |  |
| `r_allowSoftwareGL` | `0` | restart | an OpenGL hint; the Vulkan window never takes that branch | needs vid_restart saved |
| `r_aspectCorrectFonts` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_availableModes` | `""` | at once | written by the engine with the fullscreen modes it found; read by nothing here |  |
| `r_bloom_threshold_mode` | `0` | at once | Color extraction mode: 0: (r\|g\|b) >= threshold 1: (r + g + b ) / 3 >= threshold 2: luma(r, g, b) >= threshold | saved |
| `r_centerWindow` | `0` | restart | centre the window on the desktop instead of using vid_xpos and vid_ypos | needs vid_restart saved |
| `r_customheight` | `1024` | at once |  | saved |
| `r_customwidth` | `1600` | at once |  | saved |
| `r_displayRefresh` | `0` | restart | refresh rate in Hz; the OpenGL path only, Vulkan prints it and moves on | needs vid_restart |
| `r_dlightMode` | `2` | at once | Dynamic lights: 1: per-pixel on world surfaces, vertex on models 2: per-pixel everywhere | saved |
| `r_ext_gamma_control` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_fullscreen` | `0` | restart | 0 windowed, non-zero fullscreen | needs vid_restart saved |
| `r_gamma` | `1` | at once | display gamma, 0.5 to 3 | saved |
| `r_gammaShaders` | `1` | at once | Set gamma using pixel shaders inside the game window only. | **NOTHING READS IT** saved |
| `r_ignorehwgamma` | `0` | restart | 1 never sets a hardware gamma ramp | needs vid_restart saved |
| `r_mode` | `-2` | at once |  | saved |
| `r_noborder` | `0` | restart | 1 makes a windowed window borderless | needs vid_restart saved |
| `r_presentBits` | `24` | restart | Select color bits used for presentation surfaces | needs vid_restart saved |
| `r_renderHeight` | `600` | restart | render target height in pixels; only used when r_renderScale is on | needs vid_restart saved |
| `r_renderScale` | `0` | restart | Scaling mode to be used with custom render resolution: 0 - disabled 1 - nearest filtering, stretch to full size 2 - nearest filtering, preserve aspect ratio (black bars on sides) 3 - linear filtering, stretch to full size 4 - linear filtering, preserve aspect ratio (black bars on sides) | needs vid_restart saved |
| `r_renderWidth` | `800` | restart | render target width in pixels; only used when r_renderScale is on | needs vid_restart saved |
| `r_stereo` | `0` | restart | asks SDL for a stereo pixel format; the OpenGL window path only | needs vid_restart saved |
| `r_swapInterval` | `0` | at once | how frames are presented: 0 immediate, 1 vsync, 2 relaxed vsync, 3 mailbox | saved |
| `r_textureMode` | `GL_LINEAR_MIPMAP_LINEAR` | at once | texture filter, by its OpenGL name, from GL_NEAREST to GL_LINEAR_MIPMAP_LINEAR | saved |
| `r_weldModelNormals` | `1` | restart | share one normal between coincident vertexes of a character model | needs vid_restart saved |
| `r_weldModelNormalsAngle` | `120` | restart | the widest angle between two coincident normals that is still a smooth join | needs vid_restart saved |

### lighting (51)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_ambientScale` | `0.6` | at once | scales entity ambient light from the light grid; -1 forces fullbright instead |  |
| `r_autoExposure` | `0` | at once | set the tone curve's exposure from the brightness of the frame | saved |
| `r_autoExposureKey` | `0.18` | at once | the average brightness the exposure aims for | saved |
| `r_autoExposureMax` | `4` | at once | upper clamp on the auto-exposure multiplier applied to scene colour | saved |
| `r_autoExposureMin` | `0.25` | at once | lower clamp on the auto-exposure multiplier applied to scene colour | saved |
| `r_autoExposureSpeed` | `2` | at once | how fast the exposure follows the scene, per second | saved |
| `r_bloom` | `0` | restart | Enable bloom effect | needs vid_restart saved |
| `r_bloom_intensity` | `0.15` | restart | Final bloom blend factor, default is 0.15 | needs vid_restart saved |
| `r_bloom_modulate` | `0` | at once | Modulate extracted color: 0: off (color = color, i.e. no changes) 1: by itself (color = color * color) 2: by intensity (color = color * luma(color)) | saved |
| `r_bloom_threshold` | `0.05` | restart | Color level to extract to bloom texture, default is 0.05 | needs vid_restart saved |
| `r_cubeMapping` | `0` | restart | image-based lighting from cubemaps, loaded from the map's entities | needs vid_restart saved |
| `r_debuglight` | `0` | at once | prints the ambient and directed light worked out for each lit entity |  |
| `r_directedScale` | `1` | at once | scales the directed light on entities; 1 leaves the grid's own value |  |
| `r_dlightBacks` | `1` | at once | dlight non-facing surfaces for continuity | **NOTHING READS IT** saved |
| `r_dlightIntensity` | `1.0` | at once | scales dynamic light colour, 0.1 to 1 | saved |
| `r_dlightMethod` | `1` | at once | Dynamic light method: 0: CPU-based (fallback) 1: GPU-based (requires r_normalMapping and r_specularMapping enabled) | saved |
| `r_dlightSaturation` | `1` | at once | lerps dynamic light colour toward grey, 0 grey to 1 unchanged | saved |
| `r_dlightScale` | `0.8` | at once | scales dynamic light radius, 0.1 to 1 of what was asked for | saved |
| `r_dlightStyle` | `1` | at once |  | **NOTHING READS IT** |
| `r_drawSun` | `0` | at once | 0 skips the sun in the sky pass, non-zero draws it | saved |
| `r_DynamicGlow` | `0` | at once | Enable dynamic glow effect | saved |
| `r_DynamicGlowAllStages` | `0` | restart | In Vanilla certain glow stages are skipped, render those anyway | needs vid_restart saved |
| `r_DynamicGlowDelta` | `0.8f` | at once |  | **NOTHING READS IT** saved |
| `r_DynamicGlowHeight` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_DynamicGlowIntensity` | `1.13f` | at once | glow blend strength: value minus 1, clamped 0.01 to 4, becomes bloom intensity | saved |
| `r_DynamicGlowPasses` | `5` | at once |  | **NOTHING READS IT** saved |
| `r_DynamicGlowScale` | `0.25` | at once |  | **NOTHING READS IT** saved |
| `r_DynamicGlowSoft` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_DynamicGlowWidth` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_dynamiclight` | `1` | at once | 0 removes every dynamic light from the scene before it is drawn | saved |
| `r_ext_compress_lightmaps` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_fakeLightVolumes` | `1` | at once | draw the hand-built light beams retail maps carry as geometry | saved |
| `r_greyscale` | `0` | at once | desaturation of the finished frame, -1 to 1 | saved |
| `r_hdr` | `2` | restart | colour buffer: -1 four bits, 0 the window's own, 1 sixteen-bit normalised, 2 sixteen-bit float | needs vid_restart saved |
| `r_headlight` | `0` | at once | add a dynamic light at the camera | cheat |
| `r_headlightOffset` | `16 0 0` | at once | where the camera light sits: forward, left, up | cheat |
| `r_headlightRadius` | `512` | at once | radius of the camera light in world units | cheat |
| `r_lightmap` | `0` | at once | 1 shows lightmaps alone, 2 also colour-codes them by brightness | saved |
| `r_mapGreyScale` | `0` | restart | desaturates the map's own textures at load, 0 to 1 | needs vid_restart saved |
| `r_mapOverBrightBits` | `2` | restart | how much brighter the map is drawn than its lightmap says | needs vid_restart saved |
| `r_overBrightBits` | `0` | restart | overbright shift in bits, 0 to 2 | needs vid_restart saved |
| `r_shadowMap` | `1` | at once | render depth from each dynamic light into the shadow map | saved |
| `r_shadowMapBias` | `2` | at once | how far in front of a surface the shadow test starts, in world units | saved |
| `r_shadowMapDebug` | `0` | at once | draw the shadow map in the corner of the screen | cheat |
| `r_shadowMapNormalOffset` | `4` | at once | how far along the normal a shadow lookup moves, in world units | saved |
| `r_shadowMapPCF` | `1` | at once | shadow edge filter radius, in shadow map texels; 0 for a hard edge | saved |
| `r_shadowMapSize` | `1024` | restart | resolution of the shadow map, one side in pixels | needs vid_restart saved |
| `r_skyCubemap` | `1` | restart | gather the six sky faces into one cubemap; 0 keeps the six-quad box | needs vid_restart saved |
| `r_toneMap` | `0` | at once | tone curve between the scene and the interface: 0 none, 1 Hable (Uncharted 2), 2 ACES fitted | saved |
| `r_toneMapExposure` | `1` | at once | multiplier on light before the tone curve | saved |
| `r_vertexLight` | `0` | restart | 1 lights the world from vertex colours instead of lightmaps, and drops dlights | needs vid_restart saved |

### textures (18)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_colorMipLevels` | `0` | restart | tints each generated mip level to show which one a surface is using | needs vid_restart |
| `r_defaultImage` | `""` | restart | what a missing texture looks like: #rgb, #rrggbb, or the name of a file | needs vid_restart saved |
| `r_detailtextures` | `1` | restart | 0 drops stages marked detail when a material finishes parsing | needs vid_restart saved |
| `r_ext_compiled_vertex_array` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_ext_compressed_textures` | `0` | at once | 1 uploads textures as BC3 where the device supports it | saved |
| `r_ext_max_anisotropy` | `16` | restart | anisotropic samples per texel, 1 to 16, clamped to what the device allows | needs vid_restart saved |
| `r_ext_multitexture` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_ext_preferred_tc_method` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_ext_texture_env_add` | `1` | restart | 0 stops materials collapsing an added stage into one pass | needs vid_restart saved |
| `r_ext_texture_filter_anisotropic` | `16` | restart | 0 turns anisotropic filtering off, non-zero turns it on | needs vid_restart saved |
| `r_intensity` | `1` | at once | multiplier baked into every texel at upload, never below 1 |  |
| `r_nomip` | `0` | at once | Apply picmip only on worldspawn textures | saved |
| `r_picmip` | `0` | at once | mip levels dropped at load; each one halves both sides of every texture | saved |
| `r_roundImagesDown` | `1` | at once | 1 rounds a texture down to the lower power of two, 0 rounds it up | saved |
| `r_simpleMipMaps` | `1` | restart | 1 builds mip levels with a 2x2 box filter, 0 with a wider one | needs vid_restart saved |
| `r_smartpicmip` | `1` | at once | Applies r_picmip setting to map textures only. | saved |
| `r_texturebits` | `0` | at once | texture depth at upload: 16 or less packs to 16-bit, anything else is 32 | saved |
| `r_texturebitslm` | `0` | at once |  | **NOTHING READS IT** saved |

### materials (15)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_baseNormalX` | `1.0` | restart | default X scale of tangent-space normals for stages with no normalScale | needs vid_restart saved |
| `r_baseNormalY` | `1.0` | restart | default Y scale of tangent-space normals for stages with no normalScale | needs vid_restart saved |
| `r_baseParallax` | `0.05` | restart | default parallax height scale for stages that have a normal map | needs vid_restart saved |
| `r_baseSpecular` | `0.04` | restart | default specular reflectance for PBR stages, 0.04 being the dielectric value | needs vid_restart saved |
| `r_deluxeSpecular` | `1` | at once | Scale the specular response from deluxemaps | saved |
| `r_environmentMapping` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_genNormalMaps` | `0` | restart | Approximate normal maps from baked diffuse (albedo) textures | needs vid_restart saved |
| `r_neatsky` | `0` | restart | no mipmapping and no picmip on the sky, which is where the seam between skybox faces comes from | needs vid_restart saved |
| `r_normalMapping` | `1` | restart | Disable/enable normal mapping | needs vid_restart saved |
| `r_printShaders` | `0` | at once | print the name of every explicitly defined material as it is found |  |
| `r_refraction` | `1` | restart | Screen-space refraction for distorting surfaces | needs vid_restart saved |
| `r_refractionChromatic` | `0.04` | at once | How far apart the colour channels refract; 0 turns the split off | saved |
| `r_refractionScale` | `1` | at once | How far a refracting surface bends what is behind it | saved |
| `r_singleShader` | `0` | restart |  | cheat needs vid_restart |
| `r_specularMapping` | `1` | restart | Disable/enable specular mapping | needs vid_restart saved |

### geometry (10)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_autolodscalevalue` | `0` | at once | bias added to r_lodscale when picking model LOD; read-only, nothing sets it |  |
| `r_depthPrepass` | `0` | at once | fill the depth buffer with opaque geometry before shading it | saved |
| `r_lodbias` | `0` | at once | added to the model detail level chosen; higher means coarser models | saved |
| `r_lodCurveError` | `250` | at once | how much error a curved surface may have before it is subdivided further | saved |
| `r_lodscale` | `5` | at once | scales the size a model looks before its detail level drops, 0 to 20 | saved |
| `r_nocurves` | `0` | at once |  | cheat |
| `r_patchStitching` | `1` | at once | Enable stitching of neighbouring patch surfaces | saved |
| `r_subdivisions` | `4` | restart | how flat a curved surface may be before it is subdivided, in world units | needs vid_restart saved |
| `r_vbo` | `1` | restart | keep world, Ghoul2 and mdv geometry in vertex buffers | needs vid_restart saved |
| `r_znear` | `4` | at once | near clip plane in world units | saved |

### effects (21)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_drawfog` | `2` | at once | Fog mode 0 - disabled 1 - legacy fog 2 - fog collapse | saved |
| `r_flares` | `1` | at once | 0 turns light flares off | saved |
| `r_liquidCaustic` | `0.5` | at once | how much of the caustic web is applied under a liquid surface | saved |
| `r_liquidClarity` | `192` | at once | how far light gets through a liquid body, in world units | saved |
| `r_liquidFoam` | `24` | at once | how wide the band of foam at the shore is, in world units | saved |
| `r_liquidFresnel` | `1` | at once | how much of the surface turns to reflection at a grazing angle | saved |
| `r_liquidNormalScale` | `1` | at once | how steep the procedural surface normal is | saved |
| `r_liquidRefract` | `24` | at once | how far a liquid surface bends what is seen through it | saved |
| `r_liquids` | `1` | at once | shade water, slime and lava surfaces as liquids | saved |
| `r_liquidWaveScale` | `96` | at once | how many world units across one wave is | saved |
| `r_liquidWaveSpeed` | `1` | at once | how fast the waves travel | saved |
| `r_marksOnTriangleMeshes` | `0` | at once | 1 also puts decals on triangle mesh surfaces | saved |
| `r_softParticleNear` | `24` | at once | how many units in front of the camera a transparent surface has faded out completely | saved |
| `r_softParticles` | `1` | restart | fade transparent surfaces out where they meet solid geometry | needs vid_restart saved |
| `r_softParticleScale` | `32` | at once | how many units ahead of solid geometry a transparent surface starts fading | saved |
| `r_surfaceSprites` | `1` | restart | grass and foliage: 0 off, 1 on, 2 also merges the draw commands | needs vid_restart saved |
| `r_surfaceWeather` | `0` | at once |  |  |
| `r_volumetricFog` | `1` | at once | Colour fog by the map's light grid instead of one flat colour | saved |
| `r_volumetricFogSamples` | `32` | at once | Steps taken along the ray through a fog volume | saved |
| `r_volumetricFogScale` | `1.4` | at once | Brightness of the light the fog picks up; 1 means a fully lit cell reproduces the old colour | saved |
| `r_weatherScale` | `1` | at once |  | saved |

### performance (8)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_ext_alpha_to_coverage` | `0` | restart | alpha to coverage on alpha-tested surfaces, when multisampling is on | needs vid_restart saved |
| `r_ext_multisample` | `0` | at once | multisample count: 0 off, else rounded to 2, 4 or 8 and clamped to the device | saved |
| `r_ext_supersample` | `0` | restart | 1 renders at twice the width and height and downsamples on the blit | needs vid_restart saved |
| `r_finish` | `0` | at once | 1 waits for the graphics queue to go idle at the start of every view | saved |
| `r_modelpoolmegs` | `20` | at once |  | saved |
| `r_primitives` | `0` | at once |  | **NOTHING READS IT** saved |
| `r_speeds` | `0` | at once |  | cheat |
| `r_uploadQueue` | `1` | restart | upload textures through a second command buffer instead of blocking the frame | needs vid_restart saved |

### diagnostics (32)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `pano` | `0` | at once |  |  |
| `panoNumShots` | `10` | at once |  | saved |
| `r_aviMotionJpegQuality` | `100` | at once |  | **NOTHING READS IT** saved |
| `r_clear` | `0` | at once |  | cheat |
| `r_debugSort` | `0` | at once |  | cheat |
| `r_debugStyle` | `-1` | at once | light one lightmap style white and every other one black, to see what it covers | cheat |
| `r_debugSurface` | `0` | at once |  | cheat |
| `r_debugSurfaceUpdate` | `1` | at once |  |  |
| `r_debugView` | `0` | at once | show one term of the lighting instead of the frame; "debugview" lists them |  |
| `r_ghoul2noblend` | `0` | at once | Never blend between animations |  |
| `r_ghoul2nolerp` | `0` | at once | Never interpolate between animation frames |  |
| `r_ignore` | `1` | at once |  | cheat **NOTHING READS IT** |
| `r_ignoreGLErrors` | `1` | at once |  | **NOTHING READS IT** saved |
| `r_lockpvs` | `0` | at once |  | cheat |
| `r_logFile` | `0` | at once |  | cheat **NOTHING READS IT** |
| `r_measureOverdraw` | `0` | at once |  | **NOTHING READS IT** |
| `r_nobind` | `0` | at once |  | cheat **NOTHING READS IT** |
| `r_nocull` | `0` | at once |  | cheat |
| `r_noportals` | `0` | at once |  |  |
| `r_noPrecacheGLA` | `0` | at once |  | cheat **NOTHING READS IT** |
| `r_norefresh` | `0` | at once |  | cheat |
| `r_noserverghoul2` | `0` | at once |  |  |
| `r_novis` | `0` | at once |  | cheat |
| `r_portalOnly` | `0` | at once |  | cheat |
| `r_screenshotJpegQuality` | `100` | at once |  | saved |
| `r_showcluster` | `0` | at once |  | cheat |
| `r_showImages` | `0` | at once |  | cheat |
| `r_shownormals` | `0` | at once |  | cheat |
| `r_showsky` | `0` | at once |  | cheat |
| `r_showtris` | `0` | at once |  |  |
| `r_skipBackEnd` | `0` | at once |  | cheat |
| `r_verbose` | `0` | at once |  | cheat |

### other (41)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `r_allowExtensions` | `1` | restart |  | needs vid_restart saved |
| `r_autoMap` | `0` | at once |  | saved |
| `r_autoMapBackAlpha` | `0` | at once |  | **NOTHING READS IT** |
| `r_autoMapDisable` | `1` | at once |  |  |
| `r_colorbits` | `0` | restart | reported colour depth in bits, 0 means 24 | needs vid_restart saved |
| `r_cullRoofFaces` | `0` | at once |  | cheat |
| `r_deluxeMapping` | `1` | at once | Reading deluxemaps when compiled with q3map2: 0: off (approximated from lightgrid) 1: on (compiled deluxemaps) | saved |
| `r_depthbits` | `0` | restart | depth buffer bits: 16 asks for D16, anything else gives D24 | needs vid_restart saved |
| `r_device` | `-1` | restart | Select physical device to render: | needs vid_restart saved |
| `r_dissolveFreeze` | `-1` | at once | holds the screen wipe at a fixed percent 0 to 100; -1 lets it run |  |
| `r_dissolveType` | `-1` | at once | -1 picks at random, else the wipe: 0-3 linear, 4 circular out, 6 circular in | saved |
| `r_distanceCull` | `0` | at once | overrides the map's own far limit in world units; 0 keeps the map's | saved |
| `r_dither` | `0` | at once | Set dithering mode: 0 - disabled 1 - ordered | saved |
| `r_drawentities` | `1` | at once |  | cheat |
| `r_drawworld` | `1` | at once |  | cheat |
| `r_facePlaneCull` | `1` | at once | 0 stops world faces being culled by their own plane | saved |
| `r_fastsky` | `0` | at once | 0 draws the sky; 1 and up skip it and clear to a colour, and 1 also kills portals | saved |
| `r_fullbright` | `0` | at once | lightmaps white and the light grid full, so everything is evenly lit | saved |
| `r_ghoul2animsmooth` | `0.3` | at once | how much character bone motion is smoothed; only above 0 and below 1 does anything |  |
| `r_ghoul2blendmultiplier` | `1` | at once | Scale every animation blend time. 0 disables blending |  |
| `r_ghoul2timebase` | `2` | at once | which clock drives Ghoul2 animation: 0 the time the caller passed in, 1 the client clock only, 2 the client clock falling back to the server one |  |
| `r_ghoul2unsquash` | `1` | at once | Remove non-uniform scale from bone matrices. Off is what this renderer did before it was asked |  |
| `r_ghoul2unsquashaftersmooth` | `1` | at once | Remove non-uniform scale from bones after animation smoothing |  |
| `r_inGameVideo` | `1` | at once |  | saved |
| `r_markcount` | `100` | at once | how many decals of one kind are kept, up to 500; 0 or less turns marks off | saved |
| `r_offsetFactor` | `-1` | at once |  | cheat |
| `r_offsetUnits` | `-2` | at once |  | cheat |
| `r_roofCeilFloorDist` | `128` | at once |  | cheat **NOTHING READS IT** |
| `r_roofCullCeilDist` | `256` | at once |  | cheat |
| `r_sdlDriver` | `""` | at once |  |  |
| `r_stencilbits` | `8` | restart | stencil bits asked for; non-zero makes the depth attachment carry stencil | needs vid_restart saved |
| `r_uifullscreen` | `0` | at once | 1 keeps a material's lightmap stages even with r_vertexLight on |  |
| `r_uiScale` | `1` | at once | Size of the head-up display, 0.5 to 2 | saved |
| `r_windAngle` | `0` | at once |  |  |
| `r_windDampFactor` | `0.1` | at once |  |  |
| `r_windGust` | `0` | at once |  |  |
| `r_windPointForce` | `0` | at once |  |  |
| `r_windPointX` | `0` | at once |  |  |
| `r_windPointY` | `0` | at once |  |  |
| `r_windSpeed` | `0` | at once |  |  |
| `r_zproj` | `64` | at once | distance from the eye to the projection plane in world units | saved |

## audio - 22

*2 of them are cheats and belong on no screen.*

### output (6)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_initsound` | `1` | restart | 0 skips all sound init: no mixer, no sound commands, no ambient sets | needs vid_restart saved |
| `s_khz` | `44` | restart | requested output rate in kHz: 11, 22 or 44, any other value falls back to 44 | needs vid_restart saved |
| `s_mixahead` | `0.2` | at once | seconds of audio mixed ahead of the play position on each update | saved |
| `s_mixPreStep` | `0.05` | at once | seconds of mix lead taken after a buffer wrap when the DMA chunk is under 256 | saved |
| `s_sdlBits` | `16` | at once | sample format asked of SDL: 16 signed 16-bit, 8 unsigned 8-bit, anything else 16 | saved |
| `s_sdlChannels` | `2` | at once | channel count asked of SDL, 2 stereo; a mono device disables stereo panning | saved |

### volume (3)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_musicvolume` | `0.25` | at once | background music stream volume, 0 to 1, also the target for fades | saved |
| `s_volume` | `0.5` | at once | master volume for sound effects and cinematic audio, 0 to 1 | saved |
| `s_volumeVoice` | `1.0` | at once | volume for the voice channels (dialogue), 0 to 1, separate from s_volume | saved |

### music (1)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_allowDynamicMusic` | `1` | at once | 0 plays the plain streamed explore track instead of the dynamic music set | saved |

### voice (1)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_lipSyncRate` | `50` | at once | interval in ms between mouth-amplitude samples for lip sync | saved |

### diagnostics (3)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_debugdynamic` | `0` | at once |  |  |
| `s_show` | `0` | at once |  | cheat |
| `s_testsound` | `0` | at once |  | cheat |

### other (8)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `s_sdlDevSamps` | `0` | at once | SDL device buffer in samples, 0 picks 256 to 2048 from the output rate | saved |
| `s_sdlMixSamps` | `0` | at once | engine mix buffer in samples, 0 means device samples x channels x 10 | saved |
| `s_separation` | `0.5` | at once | stereo pan width: 0 hard left and right, 0.5 default spread, 1 no separation | saved |
| `s_soundpoolmegs` | `25` | at once | sound cache budget in MB trimmed at level end; negative caps it on every alloc | saved |
| `s_threshold1` | `0.3` | at once | lip sync silence cut, times the sound peak: below it the mouth counts as shut |  |
| `s_threshold2` | `4` | at once | lip sync cut between mouth levels 1 and 2, times the sound peak volume |  |
| `s_threshold3` | `6` | at once | lip sync cut between mouth levels 2 and 3, times the sound peak volume |  |
| `s_threshold4` | `8` | at once | lip sync cut between mouth levels 3 and 4, times the sound peak volume |  |

## controls - 19

### mouse (9)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_freelook` | `1` | at once | 0 makes mouse Y move forward and back and recentres the view, 1 is mouselook | saved |
| `cl_mouseAccel` | `0` | at once | extra sensitivity added per unit of mouse speed, 0 is no acceleration | saved |
| `in_mouse` | `1` | at once | 0 no mouse, 1 raw relative input, 2 warp-based input | saved |
| `m_filter` | `0` | at once | 1 averages this frame's mouse movement with the last one to smooth it | saved |
| `m_forward` | `0.25` | at once | scale from mouse Y to forward and back movement when mouselook is off | saved |
| `m_pitch` | `0.022` | at once | degrees of pitch per mouse count, negative inverts vertical look | saved |
| `m_side` | `0.25` | at once | scale from mouse X to strafe movement while +strafe is held | saved |
| `m_yaw` | `0.022` | at once | degrees of yaw per mouse count | saved |
| `sensitivity` | `5` | at once | mouse sensitivity, applied to both axes | saved |

### movement (4)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_anglespeedkey` | `1.5` | at once | multiplier on keyboard turn and look speed while +speed is held | saved |
| `cl_pitchspeed` | `140` | at once | keyboard look up and down speed in degrees per second held down | saved |
| `cl_run` | `1` | at once | 1 makes the move keys run and +speed walk, 0 is the other way round | saved |
| `cl_yawspeed` | `140` | at once | keyboard turn speed in degrees per second held down | saved |

### devices (6)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `in_joystick` | `0` | restart | 1 opens a joystick and reads it, 0 does not | needs vid_restart saved |
| `in_joystickNo` | `0` | at once | which SDL joystick to open, reset to 0 if out of range | saved |
| `in_joystickUseAnalog` | `0` | at once | 1 sends axes as analog values, 0 turns axis deflection into button presses | saved |
| `in_keyboardDebug` | `0` | at once | 1 prints scancode, keysym and character for every key event | saved |
| `in_nograb` | `0` | at once | 1 stops grabbing the mouse in a window, and forbids fullscreen | saved |
| `joy_threshold` | `0.15` | at once | joystick dead zone as a fraction of full axis deflection | saved |

## gameplay - 108

*24 of them are cheats and belong on no screen.*

### combat (25)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `d_saberCombat` | `0` | at once |  | cheat |
| `g_debugDamage` | `0` | at once |  | cheat |
| `g_debugSaberLock` | `0` | at once |  | cheat |
| `g_dismemberment` | `3` | at once |  | saved |
| `g_dismemberProbabilities` | `1` | at once | scales each NPC's chance of losing a limb; 0 uses accumulated damage instead | saved |
| `g_dismemberStoryNPCs` | `0` | at once |  | saved |
| `g_dismemberStoryTypes` | `rosh galak` | at once |  | saved |
| `g_saber` | `single_1` | at once |  | saved |
| `g_saber2` | `""` | at once |  | saved |
| `g_saber2_color` | `yellow` | at once |  | saved |
| `g_saber_color` | `yellow` | at once |  | saved |
| `g_saber_type` | `single` | at once |  | saved |
| `g_saberAnimSpeed` | `1` | at once |  | cheat saved |
| `g_saberAutoAim` | `1` | at once |  | cheat saved |
| `g_saberAutoBlocking` | `1` | at once |  | cheat saved |
| `g_saberDamageCapping` | `1` | at once |  | cheat |
| `g_saberDarkSideSaberColor` | `0` | at once | 1 turns every blade red once the light side objective has been failed | saved |
| `g_saberLockRandomNess` | `2` | at once | how rare a saber lock is: one clash in this many plus one | saved |
| `g_saberMoveSpeed` | `1` | at once |  | cheat saved |
| `g_saberNewControlScheme` | `0` | at once | 1 moves kata and special attacks onto the force focus button | saved |
| `g_saberPickuppableDroppedSabers` | `0` | at once |  | cheat |
| `g_saberRealisticCombat` | `0` | at once |  | saved |
| `g_saberRestrictForce` | `0` | at once | 1 blocks push, pull, grip, lightning and drain while a two-handed saber is lit | saved |
| `ui_disableWeaponSway` | `0` | at once |  | saved |
| `ui_forcepower_inc` | `0` | at once |  |  |

### player (10)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `g_char_color_blue` | `255` | at once |  | saved |
| `g_char_color_green` | `255` | at once |  | saved |
| `g_char_color_red` | `255` | at once |  | saved |
| `g_char_model` | `jedi_tf` | at once |  | saved |
| `g_char_skin_head` | `head_a1` | at once |  | saved |
| `g_char_skin_legs` | `lower_a1` | at once |  | saved |
| `g_char_skin_torso` | `torso_a1` | at once |  | saved |
| `g_gravity` | `800` | at once | world gravity in units per second squared |  |
| `g_speed` | `250` | at once |  | cheat |
| `g_speederControlScheme` | `2` | at once | 0 stops the player strafing in a fighter that could; anything else allows it | saved |

### npc (12)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `broadsword_waitforshot` | `0` | at once | holds a corpse's ragdoll until it is shot; 2 only when the death animation hit nothing |  |
| `cg_crosshairIdentifyTarget` | `1` | at once |  | saved |
| `cg_drawCrosshair` | `1` | at once |  | saved |
| `d_asynchronousGroupAI` | `1` | at once |  | cheat |
| `d_JediAI` | `0` | at once |  | cheat |
| `d_noGroupAI` | `0` | at once |  | cheat |
| `d_npc` | `""` | at once | limits NPC debug printing to the NPC with this targetname; empty prints for all |  |
| `d_npcai` | `0` | at once |  | cheat |
| `d_npcfreeze` | `0` | at once |  | cheat |
| `g_AIsurrender` | `0` | at once |  | cheat |
| `g_corpseRemovalTime` | `10` | at once | seconds a body lies there before it is taken away; 0 or less keeps it | saved |
| `g_npcdebug` | `0` | at once | 1 makes the use key print the targetname and class of whatever is aimed at |  |

### hud (3)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cg_g2MarksAllModels` | `0` | at once |  |  |
| `cg_marks` | `1` | at once |  | saved |
| `g_subtitles` | `0` | at once |  | saved |

### difficulty (1)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `g_spskill` | `0` | at once | difficulty: 0 easy, 1 medium, 2 hard - it drives NPC aim, reaction and force use | saved |

### diagnostics (22)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `broadsword` | `1` | at once |  |  |
| `broadsword_dircap` | `64` | at once |  |  |
| `broadsword_dontstopanim` | `0` | at once |  |  |
| `broadsword_effcorr` | `1` | at once |  |  |
| `broadsword_extra1` | `0` | at once |  |  |
| `broadsword_extra2` | `0` | at once |  |  |
| `broadsword_kickbones` | `1` | at once |  |  |
| `broadsword_kickorigin` | `1` | at once |  |  |
| `broadsword_playflop` | `1` | at once |  |  |
| `broadsword_ragtobase` | `2` | at once |  |  |
| `broadsword_smallbbox` | `0` | at once |  | **NOTHING READS IT** |
| `d_altRoutes` | `1` | at once |  | cheat |
| `d_patched` | `1` | at once |  | cheat |
| `d_slowmodeath` | `3` | at once |  | saved |
| `debug_subdivision` | `0` | at once |  | saved |
| `g_bobaDebug` | `""` | at once |  |  |
| `g_clearstats` | `1` | at once |  |  |
| `g_debugalloc` | `0` | at once |  |  |
| `g_debugMelee` | `0` | at once |  | cheat |
| `g_debugMove` | `0` | at once |  | cheat |
| `g_ICARUSDebug` | `1` | at once |  | cheat |
| `g_noFootSlideDebug` | `0` | at once |  |  |

### other (35)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cg_autoswitch` | `1` | at once | switching on pickup: 0 never, 1 to the best non-explosive, 2 to the best of any kind | saved |
| `cg_bobpitch` | `0.002` | at once |  | saved |
| `cg_bobroll` | `0.002` | at once |  | saved |
| `cg_bobup` | `0.005` | at once |  | saved |
| `cg_endcredits` | `0` | at once | 1 rolls the end credits over the screen and disconnects when they finish |  |
| `cg_gunAutoFirst` | `1` | at once |  | saved |
| `cg_runpitch` | `0.002` | at once |  | saved |
| `cg_runroll` | `0.005` | at once |  | saved |
| `cg_shadows` | `1` | at once |  | **NOTHING READS IT** saved |
| `g_allowBunnyhopping` | `0` | at once | 0 halves horizontal speed on landing, so jumps cannot be chained |  |
| `g_AnimWarning` | `1` | at once | 1 prints a warning when an animation that does not exist is asked for |  |
| `g_delayedShutdown` | `0` | at once | 1 turns the errors collected while a map loads into one fatal error |  |
| `g_inactivity` | `0` | at once | seconds without input before a client is dropped; 0 never drops one |  |
| `g_knockback` | `1000` | at once |  | cheat |
| `g_moveTrace` | `0` | at once | 1 prints a line for every simulated movement step of the local player |  |
| `g_nav1` | `""` | at once | with g_nav2, names two waypoints whose navigation edge is traced while building |  |
| `g_nav2` | `""` | at once | with g_nav1, names the other end of the navigation edge to trace |  |
| `g_navSafetyChecks` | `0` | at once |  |  |
| `g_noFootSlide` | `1` | at once | 1 scales the walk and run animations to the speed the feet are moving at |  |
| `g_noFootSlideMaxScale` | `1.5` | at once | the fastest the walk animation may be played; above it the feet slide again |  |
| `g_noFootSlideRunScale` | `150.0` | at once |  |  |
| `g_noFootSlideWalkScale` | `50.0` | at once | the speed in units per second a plain walk animation is authored for |  |
| `g_numEntities` | `0` | at once |  | cheat |
| `g_stepSlideFix` | `1` | at once | 1 stops the player stepping or sliding up slopes too steep to walk on | saved |
| `g_synchSplitAnims` | `1` | at once | 1 keeps torso and legs on the same frame when both play the same animation |  |
| `handicap` | `100` | at once | health the player starts and tops out at, 1 to 100 |  |
| `helpUsObi` | `0` | at once | 1 lets cheat cvars and cheat commands work at all |  |
| `pmove_fixed` | `0` | at once | 1 moves in fixed time steps, so jump height stops depending on the frame rate | saved |
| `pmove_msec` | `8` | at once | the size of one fixed movement step in milliseconds, 1 to 33 | saved |
| `sex` | `male` | at once | f gives the female player voice and the female sound paths | saved |
| `snd` | `jaden_fmle` | at once | which folder under sound/chars the player's own grunts and pain come from | saved |
| `ui_iscensored` | `0` | at once |  | cheat saved |
| `ui_prisonerobj_currtotal` | `0` | at once |  |  |
| `ui_prisonerobj_maxtotal` | `0` | at once | how many prisoners there are, printed into the t2_rancor objective text |  |
| `ui_prisonerobj_mintotal` | `0` | at once |  |  |

## language - 1

### other (1)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `se_language` | `english` | at once |  | saved |

## system - 90

*11 of them are cheats and belong on no screen.*

### files (10)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_inGameVideo` | `1` | at once |  | saved |
| `com_game` | `academy` | at once | Which game this is: academy or outcast. Command line only. |  |
| `com_homepath` | `""` | at once |  |  |
| `fs_basegame` | `""` | at once |  |  |
| `fs_cdpath` | `""` | at once |  |  |
| `fs_copyfiles` | `0` | at once |  |  |
| `fs_debug` | `0` | at once |  |  |
| `fs_dirbeforepak` | `0` | at once |  |  |
| `fs_game` | `""` | at once |  |  |
| `sv_compress_saved_games` | `1` | at once |  |  |

### memory (2)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `com_affinity` | `0` | at once |  | saved |
| `com_validateZone` | `0` | at once |  |  |

### logging (6)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `com_speeds` | `0` | at once |  |  |
| `com_timestamps` | `1` | at once |  | saved |
| `con_timestamps` | `0` | at once |  | saved |
| `developer` | `0` | at once |  |  |
| `logfile` | `2` | at once |  |  |
| `speedslog` | `0` | at once |  |  |

### network (19)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_framerate` | `0` | at once |  |  |
| `cl_nodelta` | `0` | at once |  |  |
| `cl_noprint` | `0` | at once |  |  |
| `cl_packetdup` | `1` | at once |  | saved |
| `cl_showmouserate` | `0` | at once |  |  |
| `cl_timeNudge` | `0` | at once |  |  |
| `cl_timeout` | `125` | at once |  |  |
| `snaps` | `20` | at once |  |  |
| `sv_fps` | `20` | at once |  |  |
| `sv_killserver` | `0` | at once |  |  |
| `sv_mapChecksum` | `""` | at once |  |  |
| `sv_paused` | `0` | at once |  |  |
| `sv_reconnectlimit` | `3` | at once |  |  |
| `sv_running` | `0` | at once |  |  |
| `sv_serverid` | `0` | at once |  |  |
| `sv_showloss` | `0` | at once |  |  |
| `sv_testsave` | `0` | at once |  |  |
| `sv_timeout` | `120` | at once |  |  |
| `sv_zombietime` | `2` | at once |  |  |

### interface (9)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_inspector` | `0` | at once | renderer inspector panel: 0 off, 1 shown, 2 shown and taking the mouse |  |
| `cl_rmlEscape` | `0` | at once | escape opens the RmlUi screens instead of the old interface |  |
| `cl_rmlMenu` | `""` | at once | an RML document to draw instead of the old menu, by path |  |
| `cl_rmlTest` | `0` | at once | draw a built-in RmlUi document over the frame; for the bench |  |
| `con_autoclear` | `1` | at once |  | saved |
| `con_height` | `0.5` | at once |  | saved |
| `con_notifytime` | `3` | at once |  |  |
| `con_opacity` | `0.8` | at once |  | saved |
| `con_scale` | `1` | at once |  | saved |

### timing (6)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `com_busyWait` | `0` | at once |  | saved |
| `com_maxfps` | `125` | at once |  | saved |
| `com_maxfpsMinimized` | `50` | at once |  | saved |
| `com_maxfpsUnfocused` | `0` | at once |  | saved |
| `fixedtime` | `0` | at once |  | cheat |
| `timescale` | `1` | at once |  | cheat |

### other (38)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `cl_allowAltEnter` | `1` | at once |  | saved |
| `cl_avidemo` | `0` | at once |  |  |
| `cl_cinematicSkipHold` | `800` | at once |  | saved |
| `cl_consoleKeys` | `~ ` 0x7e 0x60 0xb2` | at once |  | saved |
| `cl_consoleShiftRequirement` | `0` | at once |  | saved |
| `cl_consoleUseScanCode` | `1` | at once |  | saved |
| `cl_debugMove` | `0` | at once |  |  |
| `cl_newClock` | `1` | at once |  |  |
| `cl_paused` | `0` | at once |  |  |
| `cl_ratioFix` | `1` | at once |  | saved |
| `cl_running` | `0` | at once |  |  |
| `cl_shownet` | `0` | at once |  |  |
| `cl_showTimeDelta` | `0` | at once |  |  |
| `cm_noAreas` | `0` | at once |  | cheat |
| `cm_noCurves` | `0` | at once |  | cheat |
| `cm_playerCurveClip` | `1` | at once |  | cheat saved |
| `com_bootlogo` | `1` | at once |  | saved |
| `com_buildScript` | `0` | at once |  |  |
| `com_errorDialog` | `1` | at once |  | saved |
| `com_errorMessage` | `""` | at once |  |  |
| `com_G2Report` | `0` | at once |  |  |
| `com_minimized` | `0` | at once |  |  |
| `com_showtrace` | `0` | at once |  | cheat |
| `com_unfocused` | `0` | at once |  |  |
| `com_unpackLibraries` | `0` | at once |  |  |
| `debuggraph` | `0` | at once |  | cheat |
| `graphheight` | `32` | at once |  | cheat |
| `graphscale` | `1` | at once |  | cheat |
| `graphshift` | `0` | at once |  | cheat |
| `s_language` | `english` | at once |  | saved |
| `scr_conspeed` | `3` | at once |  |  |
| `se_debug` | `0` | at once |  |  |
| `showdrop` | `0` | at once |  |  |
| `showpackets` | `0` | at once |  |  |
| `sp_leet` | `0` | at once |  |  |
| `sp_show_strip` | `0` | at once |  |  |
| `sys_lowmem` | `0` | at once |  |  |
| `timegraph` | `0` | at once |  | cheat |

## state - 8

### other (8)

| setting | default | applies | what it does | |
|---|---|---|---|---|
| `activeAction` | `""` | at once |  |  |
| `mapname` | `nomap` | at once |  |  |
| `newTotalSecrets` | `0` | at once |  |  |
| `nextmap` | `""` | at once |  |  |
| `skippingCinematic` | `0` | at once |  |  |
| `spawntarget` | `""` | at once |  |  |
| `tier_storyinfo` | `0` | at once |  |  |
| `tiers_complete` | `""` | at once |  |  |

