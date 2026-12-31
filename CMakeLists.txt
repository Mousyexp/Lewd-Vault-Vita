# Lewd Vault for the PS Vita (see README.md). Build with VitaSDK:
#   cmake -S . -B build -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake && cmake --build build
# which makes build/LewdVault.vpk.
cmake_minimum_required(VERSION 3.10)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE AND DEFINED ENV{VITASDK})
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
endif()
project(LewdVault C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Lewd Vault")
# (the Title ID is where the Vita keeps the app and its data: never change it, or a new install
# loses its settings and thumbnail cache)
set(VITA_TITLEID "LWDV00001")
# The test kit (src/app/testkit.c): a separate app beside this one, "Lewd Vault Test" (LWDT00001), the same
# vault and data folder, a menu of tests first, everything logged, reports in ux0:data/LWDV00001/reports.
#   cmake -S . -B build-test -DLV_TESTKIT=ON ... && cmake --build build-test   (LewdVaultTest.vpk)
option(LV_TESTKIT "Build the test kit (LewdVaultTest.vpk) instead of the app" OFF)
set(LV_VPK_NAME ${PROJECT_NAME})
if(LV_TESTKIT)
  set(VITA_APP_NAME "Lewd Vault Test")
  set(VITA_TITLEID "LWDT00001")
  set(LV_VPK_NAME "${PROJECT_NAME}Test")
endif()
# (the test kit, for the emulator: its log says where an address isn't aligned or lies outside its array (src/core/strict.c).
#  The emulator reads and writes there all the same, a Vita may not. Slower)
option(LV_STRICT "The test kit writes down such mistakes" OFF)
set(VITA_VERSION "01.00")
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")

set(CMAKE_C_STANDARD 11)
# Tuned for the Vita's Cortex-A9 (docs: README.md, "Speed"): -O3 for the work, NEON, and the
# linker drops every function and variable nothing uses (smaller code, more of it in the I-cache).
# (room after the code for the module data vita-elf-create adds: without it, a build whose code
#  happens to end just short of a 64 KiB line fails with "segment 1 overlaps")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--defsym=__sce_headroom=0x2000")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O3 -mcpu=cortex-a9 -mtune=cortex-a9 -mfpu=neon -ffunction-sections -fdata-sections -Wall -Wno-unused-parameter -D_GNU_SOURCE")
# (every thread made goes through src/core/threads.c, the libraries' too: where it runs, and after whom)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--gc-sections -Wl,--allow-multiple-definition -Wl,--wrap=pthread_create")
# (the C library's list of open files goes through src/core/files.c, which locks it: the library doesn't)
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--wrap=__sfp -Wl,--wrap=__sfp_lock_acquire -Wl,--wrap=__sfp_lock_release")

# The sources (README.md, "The code"): src/main.c is the app, one translation unit that #includes
# src/app/*.c and src/screens/*.c in order; src/core (the vault, the network, the sites' readers: no
# drawing, tested on the PC by tests/run.sh) and src/media (pictures, videos, sounds) compile on their own.
add_executable(${PROJECT_NAME} src/main.c
  src/core/vault.c src/core/lvcrypt.c src/core/json.c src/core/net.c src/core/booru.c src/core/manga.c
  src/core/discover.c src/core/conv.c src/core/debrid.c src/core/near.c src/core/favmerge.c src/core/fold.c src/core/lists.c src/core/lists_card.c src/core/shows.c src/core/logos.c src/core/tmdb.c src/core/jav.c
  src/core/subs.c src/core/comics.c src/core/pcsync.c src/core/md5.c src/core/drive.c src/core/drive_files.c src/core/drive_sync.c src/core/mediainfo.c src/core/cond.c src/core/locks.c src/core/dump.c src/core/trail.c
  src/core/card.c src/core/shelf.c src/core/threads.c src/core/files.c src/media/image.c src/media/mark.c src/media/wide.c src/media/letter.c src/media/avif.c src/media/webpanim.c src/media/resize.c src/media/blocks.c src/media/reel.c src/media/video.c src/media/ready.c src/media/bigmem.c src/media/vmem.c src/media/stream.c src/media/hls.c src/media/remux.c src/media/heads.c src/media/shot.c src/media/sfx.c src/media/quiet.c
  src/third_party/qrcodegen.c)
# (src/app/ink.c draws the letters itself, each at its exact size)
target_include_directories(${PROJECT_NAME} PRIVATE "$ENV{VITASDK}/arm-vita-eabi/include/freetype2")
# The app's own FFmpeg (tools/build-ffmpeg.sh: VitaSDK's, with the MP4 reader and every kind of video the
# sites have), when built: MP4s then play through FFmpeg and the H.264 hardware instead of the system
# player, and all the others play at all
set(LV_FF "${CMAKE_CURRENT_SOURCE_DIR}/deps/ffmpeg")
if(EXISTS "${LV_FF}/lib/libavformat.a")
  target_include_directories(${PROJECT_NAME} BEFORE PRIVATE "${LV_FF}/include")
  target_compile_definitions(${PROJECT_NAME} PRIVATE LV_FF_MOV)
  set(LV_FFLIBS "${LV_FF}/lib/libavformat.a" "${LV_FF}/lib/libavcodec.a" "${LV_FF}/lib/libdav1d.a" "${LV_FF}/lib/libswresample.a" "${LV_FF}/lib/libswscale.a" "${LV_FF}/lib/libavutil.a")
  message(STATUS "FFmpeg: the app's own, with the MP4 reader, HEVC, VP8, VP9 and AV1")
else()
  set(LV_FFLIBS avformat avcodec swresample swscale avutil)
  message(STATUS "FFmpeg: VitaSDK's (MP4s through the system player, no WebMs; run tools/build-ffmpeg.sh)")
endif()
# libjpeg-turbo with its NEON code (tools/build-jpeg.sh), when built: VitaSDK's has none of it, and nearly every
# picture is a JPEG
set(LV_JPEG "${CMAKE_CURRENT_SOURCE_DIR}/deps/jpeg")
if(EXISTS "${LV_JPEG}/lib/libjpeg.a")
  target_include_directories(${PROJECT_NAME} BEFORE PRIVATE "${LV_JPEG}/include")
  set(LV_JPEGLIB "${LV_JPEG}/lib/libjpeg.a")
  message(STATUS "libjpeg-turbo: the app's own, with NEON")
else()
  set(LV_JPEGLIB jpeg)
  message(STATUS "libjpeg-turbo: VitaSDK's (slower; run tools/build-jpeg.sh)")
endif()
target_link_libraries(${PROJECT_NAME}
  vita2d freetype png ${LV_JPEGLIB} webp sharpyuv
  ${LV_FFLIBS} mp3lame mpg123 opus vorbis ogg
  curl ssl crypto bz2 z zstd pthread m
  SceAvPlayer_stub SceVideodec_stub_weak SceCodecEngine_stub SceAudio_stub SceGxm_stub SceDisplay_stub SceSysmodule_stub SceCtrl_stub
  SceTouch_stub ScePower_stub SceAppUtil_stub SceCommonDialog_stub SceIme_stub ScePgf_stub
  SceLibKernel_stub SceKernelThreadMgr_stub SceRtc_stub SceAppMgr_stub
  SceShellSvc_stub SceNet_stub SceNetCtl_stub SceKernelModulemgr_stub SceIofilemgr_stub SceSysmem_stub SceProcessmgr_stub SceKernelDmacMgr_stub
  SceAVConfig_stub_weak SceRegistryMgr_stub_weak
)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)
set(LV_EXTRA_FILES "")
if(LV_TESTKIT)
  target_compile_definitions(${PROJECT_NAME} PRIVATE LV_DEBUG LV_TESTKIT)
  # (the system's objects the app has, counted: src/core/objects.c)
  target_sources(${PROJECT_NAME} PRIVATE src/core/objects.c)
  foreach(kind Sema Mutex EventFlag LwMutex Thread)
    target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--wrap=sceKernelCreate${kind}" "LINKER:--wrap=sceKernelDelete${kind}")
  endforeach()
  target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--wrap=sceKernelExitDeleteThread")
  if(LV_STRICT)
    target_sources(${PROJECT_NAME} PRIVATE src/core/strict.c)
    target_compile_definitions(${PROJECT_NAME} PRIVATE LV_STRICT)
    # (for the compiler only: told to the linker too, it looks for a library the Vita's tools haven't got)
    target_compile_options(${PROJECT_NAME} PRIVATE -g1 -fsanitize=alignment,bounds,null,integer-divide-by-zero,vla-bound -fsanitize-recover=all)
    foreach(call sceGxmMapMemory sceGxmUnmapMemory sceGxmSetFragmentTexture sceGxmSetVertexStream sceGxmFinish sceGxmDisplayQueueAddEntry
            sceGxmTextureInitLinear sceGxmTextureInitLinearStrided sceGxmTextureInitSwizzled sceKernelAllocMemBlock sceKernelFreeMemBlock
            malloc calloc realloc memalign free pthread_mutex_lock)
      target_link_options(${PROJECT_NAME} PRIVATE "LINKER:--wrap=${call}")
    endforeach()
  endif()
  # (the test kit's sample videos: one of each kind the player reads, for its Video formats test)
  foreach(clip h264.mp4 h264.mkv h264.avi mpeg4.avi vp9.webm)
    list(APPEND LV_EXTRA_FILES FILE testclips/${clip} testclips/${clip})
  endforeach()
endif()
# (the LiveArea page, configured as the build's own: kept so a future frame can name its Title ID)
configure_file(sce_sys/livearea/contents/template.xml ${CMAKE_CURRENT_BINARY_DIR}/template.xml @ONLY)
vita_create_vpk(${LV_VPK_NAME}.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  ${LV_EXTRA_FILES}
  NAME ${VITA_APP_NAME}
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/heart.png sce_sys/livearea/contents/heart.png
  FILE ${CMAKE_CURRENT_BINARY_DIR}/template.xml sce_sys/livearea/contents/template.xml
  FILE font.ttf font.ttf
  FILE tools/fonts/GreatVibes-Regular.ttf script.ttf
  FILE tools/fonts/GreatVibes-OFL.txt script-OFL.txt
  FILE tools/fonts/Nunito-ExtraBold.ttf title.ttf
  FILE tools/fonts/Nunito-OFL.txt title-OFL.txt
  FILE tools/fonts/letters/brush.ttf letters/brush.ttf
  FILE tools/fonts/letters/roman.ttf letters/roman.ttf
  FILE tools/fonts/letters/uncial.ttf letters/uncial.ttf
  FILE tools/fonts/letters/gothic.ttf letters/gothic.ttf
  FILE tools/fonts/letters/drip.ttf letters/drip.ttf
  FILE tools/fonts/letters/script.ttf letters/script.ttf
  FILE tools/fonts/letters/round.ttf letters/round.ttf
  FILE tools/fonts/letters/fat.ttf letters/fat.ttf
  FILE tools/fonts/letters/tech.ttf letters/tech.ttf
  FILE tools/fonts/letters/serif.ttf letters/serif.ttf
  FILE tools/fonts/letters/tall.ttf letters/tall.ttf
  FILE tools/fonts/letters/deco.ttf letters/deco.ttf
  FILE tools/fonts/letters/swash.ttf letters/swash.ttf
  FILE tools/fonts/letters/comic.ttf letters/comic.ttf
  FILE tools/fonts/letters/LICENSES.txt letters/LICENSES.txt
  FILE certs.bin certs.bin
  FILE decor/jav_start.tsv decor/jav_start.tsv
  FILE decor/bikini.webp decor/bikini.webp
  FILE decor/corset.webp decor/corset.webp
  FILE decor/croptop.webp decor/croptop.webp
  FILE decor/sonico.webp decor/sonico.webp
  FILE decor/suit.webp decor/suit.webp
  FILE decor/tearju.webp decor/tearju.webp
  FILE decor/yoruichi.webp decor/yoruichi.webp
  FILE decor/peace.webp decor/peace.webp
  FILE decor/gym.webp decor/gym.webp
  FILE decor/wink.webp decor/wink.webp
  FILE decor/devil.webp decor/devil.webp
  FILE decor/shorts.webp decor/shorts.webp
  FILE splash.png splash.png
  FILE sce_sys/pic0.png sce_sys/pic0.png
  FILE sounds/tick.wav sounds/tick.wav
  FILE sounds/milk.wav sounds/milk.wav
  FILE sounds/soft/back.wav sounds/soft/back.wav
  FILE sounds/soft/close.wav sounds/soft/close.wav
  FILE sounds/soft/delete.wav sounds/soft/delete.wav
  FILE sounds/soft/done.wav sounds/soft/done.wav
  FILE sounds/soft/error.wav sounds/soft/error.wav
  FILE sounds/soft/more.wav sounds/soft/more.wav
  FILE sounds/soft/open.wav sounds/soft/open.wav
  FILE sounds/soft/saved.wav sounds/soft/saved.wav
  FILE sounds/soft/select.wav sounds/soft/select.wav
  FILE sounds/soft/slideshow.wav sounds/soft/slideshow.wav
  FILE sounds/soft/start.wav sounds/soft/start.wav
  FILE sounds/soft/tab.wav sounds/soft/tab.wav
  FILE sounds/soft/tick.wav sounds/soft/tick.wav
  FILE sounds/soft/toggle.wav sounds/soft/toggle.wav
  FILE sounds/retro/back.wav sounds/retro/back.wav
  FILE sounds/retro/close.wav sounds/retro/close.wav
  FILE sounds/retro/delete.wav sounds/retro/delete.wav
  FILE sounds/retro/done.wav sounds/retro/done.wav
  FILE sounds/retro/error.wav sounds/retro/error.wav
  FILE sounds/retro/more.wav sounds/retro/more.wav
  FILE sounds/retro/open.wav sounds/retro/open.wav
  FILE sounds/retro/saved.wav sounds/retro/saved.wav
  FILE sounds/retro/select.wav sounds/retro/select.wav
  FILE sounds/retro/slideshow.wav sounds/retro/slideshow.wav
  FILE sounds/retro/start.wav sounds/retro/start.wav
  FILE sounds/retro/tab.wav sounds/retro/tab.wav
  FILE sounds/retro/tick.wav sounds/retro/tick.wav
  FILE sounds/retro/toggle.wav sounds/retro/toggle.wav
  FILE sounds/bubbly/back.wav sounds/bubbly/back.wav
  FILE sounds/bubbly/close.wav sounds/bubbly/close.wav
  FILE sounds/bubbly/delete.wav sounds/bubbly/delete.wav
  FILE sounds/bubbly/done.wav sounds/bubbly/done.wav
  FILE sounds/bubbly/error.wav sounds/bubbly/error.wav
  FILE sounds/bubbly/more.wav sounds/bubbly/more.wav
  FILE sounds/bubbly/open.wav sounds/bubbly/open.wav
  FILE sounds/bubbly/saved.wav sounds/bubbly/saved.wav
  FILE sounds/bubbly/select.wav sounds/bubbly/select.wav
  FILE sounds/bubbly/slideshow.wav sounds/bubbly/slideshow.wav
  FILE sounds/bubbly/start.wav sounds/bubbly/start.wav
  FILE sounds/bubbly/tab.wav sounds/bubbly/tab.wav
  FILE sounds/bubbly/tick.wav sounds/bubbly/tick.wav
  FILE sounds/bubbly/toggle.wav sounds/bubbly/toggle.wav
  FILE sounds/select.wav sounds/select.wav
  FILE sounds/back.wav sounds/back.wav
  FILE sounds/toggle.wav sounds/toggle.wav
  FILE sounds/open.wav sounds/open.wav
  FILE sounds/close.wav sounds/close.wav
  FILE sounds/tab.wav sounds/tab.wav
  FILE sounds/error.wav sounds/error.wav
  FILE sounds/saved.wav sounds/saved.wav
  FILE sounds/done.wav sounds/done.wav
  FILE sounds/delete.wav sounds/delete.wav
  FILE sounds/slideshow.wav sounds/slideshow.wav
  FILE sounds/more.wav sounds/more.wav
  FILE sounds/start.wav sounds/start.wav
  FILE ui/icons.png ui/icons.png
  FILE sites/danbooru.png sites/danbooru.png
  FILE sites/yandere.png sites/yandere.png
  FILE sites/konachan.png sites/konachan.png
  FILE sites/xcomics.png sites/xcomics.png
  FILE sites/xbooru.png sites/xbooru.png
  FILE sites/tbib.png sites/tbib.png
  FILE sites/hypnohub.png sites/hypnohub.png
  FILE sites/rule34video.png sites/rule34video.png
  FILE sites/eshuushuu.png sites/eshuushuu.png
  FILE sites/xvideos.png sites/xvideos.png
  FILE sites/hentaiworld.png sites/hentaiworld.png
  FILE sites/hentaicloud.png sites/hentaicloud.png
  FILE sites/hentaicity.png sites/hentaicity.png
  FILE sites/hentaiocean.png sites/hentaiocean.png
  FILE sites/hentaifox.png sites/hentaifox.png
  FILE sites/asmhentai.png sites/asmhentai.png
  FILE sites/hentaiera.png sites/hentaiera.png
  FILE sites/nhentaixxx.png sites/nhentaixxx.png
  FILE sites/hentaizap.png sites/hentaizap.png
  FILE sites/hentaienvy.png sites/hentaienvy.png
  FILE sites/3hentai.png sites/3hentai.png
  FILE sites/hentaihand.png sites/hentaihand.png
  FILE sites/manhwa18.png sites/manhwa18.png
  FILE sites/hentaiwebtoon.png sites/hentaiwebtoon.png
  FILE sites/mangadistrict.png sites/mangadistrict.png
  FILE sites/multporn.png sites/multporn.png
  FILE sites/freeadultcomix.png sites/freeadultcomix.png
  FILE sites/hentairox.png sites/hentairox.png
  FILE sites/hentaimanga.png sites/hentaimanga.png
  FILE sites/manga18fx.png sites/manga18fx.png
  FILE sites/manhwaden.png sites/manhwaden.png
  FILE sites/booruio.png sites/booruio.png
  FILE sites/r34anime.png sites/r34anime.png
  FILE sites/safebooru.png sites/safebooru.png
  FILE sites/dancomics.png sites/dancomics.png
  FILE sites/mangadex.png sites/mangadex.png
  FILE sites/ehentai.png sites/ehentai.png
  FILE sites/gelbooru.png sites/gelbooru.png
  FILE sites/rule34.png sites/rule34.png
  FILE sites/sakugabooru.png sites/sakugabooru.png
  FILE sites/hanime.png sites/hanime.png
  FILE sites/missav.png sites/missav.png
  FILE sites/hentaimoon.png sites/hentaimoon.png
  FILE sites/hentaigasm.png sites/hentaigasm.png
  FILE sites/miohentai.png sites/miohentai.png
  FILE sites/hentaimama.png sites/hentaimama.png
  FILE sites/4chan.png sites/4chan.png
  FILE sites/allgirl.png sites/allgirl.png
  FILE sites/hgoon.png sites/hgoon.png
  FILE sites/myfapbooru.png sites/myfapbooru.png
  FILE sites/censored.png sites/censored.png
  FILE sites/dominatrix.png sites/dominatrix.png
  FILE sites/blacked.png sites/blacked.png
  FILE sites/drunkenpumken.png sites/drunkenpumken.png
  FILE sites/comicporn.png sites/comicporn.png
  FILE sites/animesex.png sites/animesex.png
  FILE sites/debrid.png sites/debrid.png
  FILE sites/hentaiplay.png sites/hentaiplay.png
  FILE sites/hentaiprn.png sites/hentaiprn.png
  FILE sites/hentaisea.png sites/hentaisea.png
  FILE sites/hentaiuncensored.png sites/hentaiuncensored.png
  FILE sites/rule34s.png sites/rule34s.png
  FILE sites/rule34xyz.png sites/rule34xyz.png
  FILE sites/redgifs.png sites/redgifs.png
  FILE sites/eporner.png sites/eporner.png
  FILE sites/pornogifs.png sites/pornogifs.png
  FILE sites/gifporntube.png sites/gifporntube.png
  FILE sites/freehentai.png sites/freehentai.png
  FILE sites/thatpervert.png sites/thatpervert.png
  FILE sites/hardcoregify.png sites/hardcoregify.png
  FILE sites/hentaigifz.png sites/hentaigifz.png
  FILE sites/whentai.png sites/whentai.png
  FILE sites/hentaigif.png sites/hentaigif.png
  FILE sites/porngifs.png sites/porngifs.png
  FILE sites/add.png sites/add.png
  FILE sites/hstream.png sites/hstream.png
  FILE sites/hentaverse.png sites/hentaverse.png
  FILE sites/hentaibros.png sites/hentaibros.png
  FILE sites/hanimu.png sites/hanimu.png
  FILE sites/javgg.png sites/javgg.png
  FILE sites/hentaiyoga.png sites/hentaiyoga.png
  FILE sites/nozomi.png sites/nozomi.png
  FILE sites/kusowanka.png sites/kusowanka.png
  FILE sites/pixiv.png sites/pixiv.png
  FILE sites/hentai20.png sites/hentai20.png
  FILE sites/hentai18.png sites/hentai18.png
  FILE sites/omegascans.png sites/omegascans.png
  FILE sites/toontop.png sites/toontop.png
  FILE sites/eahentai.png sites/eahentai.png
  FILE sites/2hentai.png sites/2hentai.png
  FILE sites/hentalk.png sites/hentalk.png
  FILE sites/rawdex.png sites/rawdex.png
  FILE sites/jav.png sites/jav.png
)
