#!/bin/sh
# player_media.sh DIR: the videos tests/player_test.c plays, made with ffmpeg. Each picture shows its number
# as 13 black and white bars (its bits); every 64 samples of the sound have one value, one more each time.
set -e
d=$1
pic() { echo "color=s=26x2:r=$1:d=$2,geq=lum='if(mod(floor(N/pow(2,floor(X/2))),2),235,16)':cb=128:cr=128,scale=${3:-338:180}:flags=neighbor,format=yuv420p"; }
snd() { echo "aevalsrc='(1+floor(n/64))/32768|5000/32768':s=48000:d=$1"; }
x264="-c:v libx264 -preset veryfast -bf 2 -x264-params scenecut=0"
pcm="-c:a pcm_s16le"
f() { ffmpeg -v error -nostdin -y "$@"; }
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" $x264 -g 60 $pcm -movflags +faststart "$d/a.mov" &
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" $x264 -g 60 $pcm "$d/end.mov" & # (its index at the end)
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" $x264 -g 360 $pcm "$d/longgop.mov" &
f -f lavfi -i "$(pic 30 2)" -f lavfi -i "$(snd 2)" $x264 -g 60 $pcm "$d/clip.mov" &
wait
f -f lavfi -i "$(pic 30 6)" -f lavfi -i "$(snd 2)" $x264 -g 60 $pcm "$d/shortsnd.mov" &
f -f lavfi -i "$(pic 30 3)" -f lavfi -i "$(snd 5)" $x264 -g 60 $pcm "$d/longsnd.mov" &
f -f lavfi -i "$(pic 30 8)" -f lavfi -i "$(snd 8)" -af "aselect='not(between(t,2,4))'" $x264 -g 60 $pcm "$d/hole.mkv" &
f -f lavfi -i "$(pic 30 8)" -f lavfi -i "$(snd 8)" -af "aselect='gte(t,3)'" $x264 -g 60 $pcm "$d/latesnd.mkv" &
wait
f -f lavfi -i "$(pic 30 8)" $x264 -g 60 "$d/mute.mov" &
# (two sounds: silence, said to be English, and then the one that belongs to it, said to be Japanese)
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "aevalsrc=0|0:s=48000:d=12" -f lavfi -i "$(snd 12)" -map 0 -map 1 -map 2 $x264 -g 60 $pcm -metadata:s:a:0 language=eng -metadata:s:a:1 language=jpn "$d/dual.mov" &
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" $x264 -g 60 $pcm -output_ts_offset 7 "$d/offset.mkv" &
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 300k -g 60 $pcm "$d/vp9.mkv" &
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "$(snd 12)" -c:v mpeg4 -q:v 4 -bf 2 -g 60 $pcm "$d/mp4v.avi" &
wait
for r in 24000/1001 24 25 30000/1001 50 60000/1001 60; do
  f -f lavfi -i "$(pic $r 8)" -f lavfi -i "$(snd 8)" $x264 -g 100 $pcm "$d/r$(echo $r | tr / _).mov" &
done
wait
f -f lavfi -i "$(pic 30 6 1300:720)" -f lavfi -i "$(snd 6)" -c:v libvpx -deadline realtime -cpu-used 8 -b:v 900k -g 60 $pcm "$d/big.mkv" &
f -f lavfi -i "$(pic 30 6 480:854)" -f lavfi -i "$(snd 6)" -c:v libvpx -deadline realtime -cpu-used 8 -b:v 500k -g 60 $pcm "$d/tall.mkv" &
# (its last third's bytes come ten times as thick: noise under the bars)
f -f lavfi -i "$(pic 30 12)" -f lavfi -i "color=s=338x60:r=30:d=12,noise=alls=70:allf=t:enable='gte(t,8)',format=yuv420p" -f lavfi -i "$(snd 12)" \
  -filter_complex "[0][1]overlay=0:120" -map 2:a $x264 -g 60 -c:a aac -b:a 64k -movflags +faststart "$d/uneven.mov" &
beep() { echo "aevalsrc='0.5*sin(2*PI*1000*t)*lt(mod(t,1),0.1)':s=$1:d=20"; } # (a beep every second)
f -f lavfi -i "$(pic 30 20)" -f lavfi -i "$(beep 44100)" $x264 -g 60 -c:a aac -b:a 128k -movflags +faststart "$d/beeps.mp4" &
f -f lavfi -i "$(pic 30 20)" -f lavfi -i "$(beep 48000)" -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 300k -g 60 -c:a libopus -b:a 96k "$d/beeps.webm" &
# (as big as they come: noise under the bars)
noisy() { f -f lavfi -i "$(pic 30 20)" -f lavfi -i "color=s=338x60:r=30:d=20,noise=alls=70:allf=t,format=yuv420p" -f lavfi -i "$(beep 48000)" -filter_complex "[0][1]overlay=0:120" -map 2:a "$@"; }
# (in fragments, as streaming sites cut them: with no table of them all, and with one at its start.)
noisy $x264 -g 60 -c:a aac -b:a 128k -movflags frag_keyframe+empty_moov+default_base_moof "$d/frag.mp4" &
noisy $x264 -g 60 -c:a aac -b:a 128k -movflags frag_keyframe+empty_moov+default_base_moof+global_sidx "$d/sidx.mp4" &
wait
f -f lavfi -i "$(pic 60 50 52:16)" -f lavfi -i "$(snd 50)" $x264 -g 120 $pcm "$d/long60.mov" &
f -f lavfi -i "$(pic 30 6)" -f lavfi -i "$(snd 6)" $x264 -refs 9 -g 60 $pcm "$d/refs9.mov" & # (looks back at up to nine pictures)
f -f lavfi -i "$(pic 30 2)" -f lavfi -i "$(snd 2)" $x264 -pix_fmt yuv420p10le -g 60 $pcm "$d/ten.mov" & # (ten bits a colour)
wait
# (1080p, wide and upright, and sixty a second of it, of level 4.2; 720p upright. And sixty a second the way most
#  encoders make them: every other picture is one that nothing else is decoded from)
f -f lavfi -i "$(pic 30 4 1920:1080)" -f lavfi -i "$(snd 4)" $x264 -refs 4 -g 60 $pcm "$d/wide.mov" &
f -f lavfi -i "$(pic 30 4 1080:1920)" -f lavfi -i "$(snd 4)" $x264 -refs 4 -g 60 $pcm "$d/up.mov" &
f -f lavfi -i "$(pic 24 6 1280:720)" -f lavfi -i "$(snd 6)" $x264 -refs 4 -level 2.1 -g 48 $pcm "$d/low.mov" & # (says far too low a level)
f -f lavfi -i "$(pic 60 4 1920:1080)" -f lavfi -i "$(snd 4)" $x264 -refs 4 -level 4.2 -g 120 $pcm "$d/wide60.mov" &
wait
f -f lavfi -i "$(pic 30 4 720:1056)" -f lavfi -i "$(snd 4)" $x264 -refs 3 -g 60 $pcm "$d/up1056.mov" &
f -f lavfi -i "$(pic 30 4 720:1280)" -f lavfi -i "$(snd 4)" $x264 -refs 4 -g 60 $pcm "$d/up720.mov" &
f -f lavfi -i "$(pic 60 16 416:240)" -f lavfi -i "$(snd 16)" -c:v libx264 -preset veryfast -bf 3 -x264-params scenecut=0:b-adapt=0:b-pyramid=normal -g 120 $pcm "$d/sixty.mov" &
wait
# (in software: sixty a second, with none that could be left out; bigger than any frame of the player's; and the other
#  kinds of video there are, those this ffmpeg can make)
f -f lavfi -i "$(pic 60 8 416:240)" -f lavfi -i "$(snd 8)" -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -b:v 300k -g 120 $pcm "$d/v60.mkv" &
f -f lavfi -i "$(pic 30 3 2560:1440)" -f lavfi -i "$(snd 3)" -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -row-mt 1 -b:v 1M -g 60 $pcm "$d/four.mkv" &
has() { ffmpeg -hide_banner -encoders 2>/dev/null | grep -q " $1 "; }
kind() { n=$1; c=$2; shift 2; ! has $c || f -f lavfi -i "$(pic 30 4)" -f lavfi -i "$(beep 48000)" -t 4 -c:v $c "$@" "$d/$n"; }
wait
kind hevc.mp4 libx265 -preset ultrafast -x265-params log-level=error:keyint=60 -tag:v hvc1 -c:a aac &
kind av1.webm libsvtav1 -preset 12 -g 60 -svtav1-params film-grain=0 -c:a libopus 2>/dev/null &
kind ms.avi msmpeg4v2 -q:v 4 -g 60 -c:a mp2 &
kind wm.mkv wmv2 -q:v 4 -g 60 -c:a wmav2 &
wait
kind m2.mkv mpeg2video -q:v 4 -bf 2 -g 30 -c:a mp2 &
kind flv.mkv flv -q:v 4 -g 60 -c:a aac &
kind mj.avi mjpeg -q:v 4 -c:a pcm_s16le &
kind h263.mkv h263 -s 352x288 -q:v 4 -g 60 -c:a aac &
wait
# (pictures kept in other ways: ten bits a colour and colours at half their width, only light, RGB, colours at full size)
bare() { n=$1; c=$2; shift 2; ! has $c || f -f lavfi -i "$(pic 30 2)" -t 2 -c:v $c "$@" "$d/$n"; }
bare deep.mkv ffv1 -pix_fmt yuv422p10le &
bare grey.mkv ffv1 -pix_fmt gray &
bare rgb.mkv ffv1 -pix_fmt gbrp10le &
bare whole.mkv ffv1 -pix_fmt yuv444p &
wait
# (and the older files, whose header doesn't say what's in them)
kind flv.flv flv -q:v 4 -g 60 -c:a aac &
kind mpeg.mpg mpeg1video -q:v 4 -bf 2 -g 30 -c:a mp2 &
kind wm.wmv wmv2 -q:v 4 -g 60 -c:a wmav2 &
f -f lavfi -i "$(pic 30 4)" -f lavfi -i "$(snd 4)" $x264 -g 60 -c:a aac "$d/h264.ts" &
wait
f -f lavfi -i "$(pic 30 4)" -f lavfi -i "$(snd 4)" $x264 -g 60 -c:a aac "$d/h264.flv" &
# (what's found in old files, and in a camera's, an editor's or a disc's: pictures in palettes, in RGB, a quarter of the
#  colours in a row, ten bits at half the width; and the sounds of discs and of television)
kind dv.avi dvvideo -s 720x480 -r 30000/1001 -pix_fmt yuv411p -c:a pcm_s16le &
kind pro.mov prores_ks -profile:v 0 -pix_fmt yuv422p10le -c:a pcm_s24le &
kind rle.mov qtrle -pix_fmt rgb24 -c:a pcm_s16be &
kind huff.avi huffyuv -pix_fmt yuv422p -c:a adpcm_ms &
wait
kind ut.avi utvideo -c:a pcm_f32le &
kind cram.avi msvideo1 -s 336x180 -pix_fmt rgb555 -c:a adpcm_yamaha &
kind rle.avi msrle -pix_fmt pal8 -c:a pcm_u8 &
kind svq.mov svq1 -q:v 3 -c:a adpcm_ima_qt &
wait
kind h261.mkv h261 -s 352x288 -q:v 4 -g 60 -c:a flac &
kind screen.flv flashsv -s 352x288 -pix_fmt bgr24 -c:a nellymoser -ar 44100 -ac 1 &
kind dnx.mov dnxhd -profile:v dnxhr_lb -pix_fmt yuv422p -c:a alac &
wait
kind h264dts.mkv libx264 -g 60 -c:a dca -strict -2 &
kind h264hd.mkv libx264 -g 60 -c:a truehd -strict -2 &
kind h264latm.ts libx264 -g 60 -c:a aac -mpegts_flags latm &
kind disc.mpg mpeg2video -q:v 4 -bf 2 -g 30 -c:a pcm_dvd &
wait
