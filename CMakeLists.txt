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

# The sources (README.md, "The code"): src/main.c is the app, one translation unit that #includes
# src/app/*.c and src/screens/*.c in order; src/core (the vault, the network, the sites' readers: no
# drawing, tested on the PC by tests/run.sh) and src/media (pictures, videos, sounds) compile on their own.
add_executable(${PROJECT_NAME} src/main.c
  src/core/vault.c src/core/lvcrypt.c src/core/json.c src/core/net.c src/core/booru.c src/core/manga.c
  src/core/discover.c src/core/conv.c src/core/favmerge.c src/core/drive.c src/core/mediainfo.c src/core/cond.c
  src/core/threads.c src/media/image.c src/media/resize.c src/media/video.c src/media/vmem.c src/media/stream.c src/media/sfx.c
  src/third_party/qrcodegen.c)
# Google Drive: a build can carry a "TVs and Limited Input devices" key of the PC's Google Cloud project
# (CI secrets; never in the repository). Without one, it's typed in once on the Vita.
if(NOT "$ENV{LEWD_VAULT_GOOGLE_TV_CLIENT_ID}" STREQUAL "" AND NOT "$ENV{LEWD_VAULT_GOOGLE_TV_CLIENT_SECRET}" STREQUAL "")
  target_compile_definitions(${PROJECT_NAME} PRIVATE
    LV_GOOGLE_TV_ID="$ENV{LEWD_VAULT_GOOGLE_TV_CLIENT_ID}" LV_GOOGLE_TV_SECRET="$ENV{LEWD_VAULT_GOOGLE_TV_CLIENT_SECRET}")
endif()
# The app's own FFmpeg (tools/build-ffmpeg.sh: VitaSDK's, with the MP4 reader and VP8 and VP9), when
# built: MP4s then play through FFmpeg and the H.264 hardware instead of the system player, and WebMs do
set(LV_FF "${CMAKE_CURRENT_SOURCE_DIR}/deps/ffmpeg")
if(EXISTS "${LV_FF}/lib/libavformat.a")
  target_include_directories(${PROJECT_NAME} BEFORE PRIVATE "${LV_FF}/include")
  target_compile_definitions(${PROJECT_NAME} PRIVATE LV_FF_MOV)
  set(LV_FFLIBS "${LV_FF}/lib/libavformat.a" "${LV_FF}/lib/libavcodec.a" "${LV_FF}/lib/libswresample.a" "${LV_FF}/lib/libswscale.a" "${LV_FF}/lib/libavutil.a")
  message(STATUS "FFmpeg: the app's own, with the MP4 reader, VP8 and VP9")
else()
  set(LV_FFLIBS avformat avcodec swresample swscale avutil)
  message(STATUS "FFmpeg: VitaSDK's (MP4s through the system player, no WebMs; run tools/build-ffmpeg.sh)")
endif()
target_link_libraries(${PROJECT_NAME}
  vita2d freetype png turbojpeg webp sharpyuv
  ${LV_FFLIBS} mp3lame mpg123 opus vorbis ogg
  curl ssl crypto bz2 z zstd pthread m
  SceAvPlayer_stub SceVideodec_stub SceCodecEngine_stub SceAudio_stub SceGxm_stub SceDisplay_stub SceSysmodule_stub SceCtrl_stub
  SceTouch_stub ScePower_stub SceAppUtil_stub SceCommonDialog_stub SceIme_stub ScePgf_stub
  SceLibKernel_stub SceKernelThreadMgr_stub SceRtc_stub SceAppMgr_stub SceLiveArea_stub
  SceShellSvc_stub SceNet_stub SceNetCtl_stub SceKernelModulemgr_stub SceIofilemgr_stub SceSysmem_stub SceProcessmgr_stub
)

vita_create_self(eboot.bin ${PROJECT_NAME} UNSAFE)
set(LV_EXTRA_FILES "")
if(LV_TESTKIT)
  target_compile_definitions(${PROJECT_NAME} PRIVATE LV_DEBUG LV_TESTKIT)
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
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${CMAKE_CURRENT_BINARY_DIR}/template.xml sce_sys/livearea/contents/template.xml
  FILE font.ttf font.ttf
  FILE tools/fonts/GreatVibes-Regular.ttf script.ttf
  FILE tools/fonts/GreatVibes-OFL.txt script-OFL.txt
  FILE certs.bin certs.bin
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
  FILE ui/chev_l.png ui/chev_l.png
  FILE ui/eco.png ui/eco.png
  FILE ui/lock.png ui/lock.png
  FILE ui/crown.png ui/crown.png
  FILE ui/calendar.png ui/calendar.png
  FILE ui/alert.png ui/alert.png
  FILE ui/unlock.png ui/unlock.png
  FILE ui/speaker.png ui/speaker.png
  FILE ui/bell.png ui/bell.png
  FILE ui/note.png ui/note.png
  FILE ui/cloud.png ui/cloud.png
  FILE ui/key.png ui/key.png
  FILE ui/phone.png ui/phone.png
  FILE ui/stopc.png ui/stopc.png
  FILE ui/signout.png ui/signout.png
  FILE ui/calc.png ui/calc.png
  FILE ui/tlock.png ui/tlock.png
  FILE ui/pulse.png ui/pulse.png
  FILE ui/palette.png ui/palette.png
  FILE ui/layers.png ui/layers.png
  FILE ui/convert.png ui/convert.png
  FILE ui/folder.png ui/folder.png
  FILE ui/textsize.png ui/textsize.png
  FILE ui/drop.png ui/drop.png
  FILE ui/sdcard.png ui/sdcard.png
  FILE ui/glow.png ui/glow.png
  FILE ui/hash.png ui/hash.png
  FILE ui/file_x.png ui/file_x.png
  FILE ui/orphan.png ui/orphan.png
  FILE ui/ruler.png ui/ruler.png
  FILE ui/vf_fit.png ui/vf_fit.png
  FILE ui/vf_fill.png ui/vf_fill.png
  FILE ui/vf_orig.png ui/vf_orig.png
  FILE ui/vf_width.png ui/vf_width.png
  FILE ui/vf_stretch.png ui/vf_stretch.png
  FILE ui/vo_land.png ui/vo_land.png
  FILE ui/vo_port.png ui/vo_port.png
  FILE ui/big_search.png ui/big_search.png
  FILE ui/big_heart.png ui/big_heart.png
  FILE ui/big_check.png ui/big_check.png
  FILE ui/big_stack.png ui/big_stack.png
  FILE ui/big_tray.png ui/big_tray.png
  FILE ui/big_book.png ui/big_book.png
  FILE ui/fd_classic.png ui/fd_classic.png
  FILE ui/fd_round.png ui/fd_round.png
  FILE ui/fd_open.png ui/fd_open.png
  FILE ui/fd_heart.png ui/fd_heart.png
  FILE ui/fd_star.png ui/fd_star.png
  FILE ui/fd_stack.png ui/fd_stack.png
  FILE ui/fd_classic_l.png ui/fd_classic_l.png
  FILE ui/fd_round_l.png ui/fd_round_l.png
  FILE ui/fd_open_l.png ui/fd_open_l.png
  FILE ui/fd_heart_l.png ui/fd_heart_l.png
  FILE ui/fd_star_l.png ui/fd_star_l.png
  FILE ui/fd_stack_l.png ui/fd_stack_l.png
  FILE ui/moon.png ui/moon.png
  FILE ui/trash.png ui/trash.png
  FILE ui/undo.png ui/undo.png
  FILE ui/sec_sliders.png ui/sec_sliders.png
  FILE ui/sec_play.png ui/sec_play.png
  FILE ui/sec_lock.png ui/sec_lock.png
  FILE ui/sec_wifi.png ui/sec_wifi.png
  FILE ui/sec_photos.png ui/sec_photos.png
  FILE ui/sec_book.png ui/sec_book.png
  FILE ui/sec_xmark.png ui/sec_xmark.png
  FILE ui/sec_heart.png ui/sec_heart.png
  FILE ui/sec_swipe.png ui/sec_swipe.png
  FILE ui/chev_r.png ui/chev_r.png
  FILE ui/refresh.png ui/refresh.png
  FILE ui/all.png ui/all.png
  FILE ui/album.png ui/album.png
  FILE ui/bookmark.png ui/bookmark.png
  FILE ui/direction.png ui/direction.png
  FILE ui/eraser.png ui/eraser.png
  FILE ui/eye.png ui/eye.png
  FILE ui/eye_off.png ui/eye_off.png
  FILE ui/flame.png ui/flame.png
  FILE ui/grid.png ui/grid.png
  FILE ui/history.png ui/history.png
  FILE ui/hourglass.png ui/hourglass.png
  FILE ui/newest.png ui/newest.png
  FILE ui/oldest.png ui/oldest.png
  FILE ui/pages.png ui/pages.png
  FILE ui/rotate.png ui/rotate.png
  FILE ui/save.png ui/save.png
  FILE ui/scroll.png ui/scroll.png
  FILE ui/shuffle.png ui/shuffle.png
  FILE ui/sparkle.png ui/sparkle.png
  FILE ui/stack.png ui/stack.png
  FILE ui/star.png ui/star.png
  FILE ui/swipe.png ui/swipe.png
  FILE ui/tap.png ui/tap.png
  FILE ui/touchpad.png ui/touchpad.png
  FILE ui/zoom.png ui/zoom.png
  FILE ui/tag.png ui/tag.png
  FILE ui/wifi.png ui/wifi.png
  FILE ui/back.png ui/back.png
  FILE ui/book.png ui/book.png
  FILE ui/compass.png ui/compass.png
  FILE ui/compass_fill.png ui/compass_fill.png
  FILE ui/film.png ui/film.png
  FILE ui/clip.png ui/clip.png
  FILE ui/camera.png ui/camera.png
  FILE ui/kind_image.png ui/kind_image.png
  FILE ui/kind_image_l.png ui/kind_image_l.png
  FILE ui/kind_clip.png ui/kind_clip.png
  FILE ui/kind_clip_l.png ui/kind_clip_l.png
  FILE ui/kind_camera.png ui/kind_camera.png
  FILE ui/kind_camera_l.png ui/kind_camera_l.png
  FILE ui/kind_book.png ui/kind_book.png
  FILE ui/kind_book_l.png ui/kind_book_l.png
  FILE ui/gear.png ui/gear.png
  FILE ui/gear_fill.png ui/gear_fill.png
  FILE ui/heart.png ui/heart.png
  FILE ui/heart_fill.png ui/heart_fill.png
  FILE ui/heart_big.png ui/heart_big.png
  FILE ui/image.png ui/image.png
  FILE ui/info.png ui/info.png
  FILE ui/more.png ui/more.png
  FILE ui/photos.png ui/photos.png
  FILE ui/photos_fill.png ui/photos_fill.png
  FILE ui/library.png ui/library.png
  FILE ui/library_fill.png ui/library_fill.png
  FILE ui/stats.png ui/stats.png
  FILE ui/play.png ui/play.png
  FILE ui/play_fill.png ui/play_fill.png
  FILE ui/plus.png ui/plus.png
  FILE ui/search.png ui/search.png
  FILE ui/sliders.png ui/sliders.png
  FILE ui/sort.png ui/sort.png
  FILE ui/xmark.png ui/xmark.png
  FILE ui/check.png ui/check.png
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
  FILE sites/justmanga.png sites/justmanga.png
  FILE sites/pururin.png sites/pururin.png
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
  FILE sites/add.png sites/add.png
)
