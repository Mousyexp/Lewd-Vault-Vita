#!/bin/sh
# shot_media.sh DIR: the videos of tests/shot_test.c. Red, then green from 30 % on, then blue from 45 % on, with something moving
set -e
d=$1
f() { ffmpeg -y -hide_banner -loglevel error "$@"; }
src() { # seconds, size, the colour of the middle part
  echo "color=red:s=$2:r=24:d=$1,drawbox=x=iw/4:y=ih/4:w=iw/2:h=ih/2:color=black@0.4:t=fill,drawbox=color=$3:t=fill:enable='between(t,$1*0.3,$1*0.45)',drawbox=color=blue:t=fill:enable='gte(t,$1*0.45)',drawbox=x=iw/2:y=ih/8:w=iw/3:h=ih/2:color=white:t=fill:enable='not(between(t,$1*0.3,$1*0.45)*$4)',format=yuv420p"
}
a="-f lavfi -i sine=440:d=24"
f -f lavfi -i "$(src 24 640x360 green 0)" $a -c:v libx264 -preset ultrafast -g 12 -c:a aac -movflags +faststart "$d/front.mp4" &
f -f lavfi -i "$(src 24 640x360 green 0)" $a -c:v libx264 -preset ultrafast -g 12 -c:a aac "$d/back.mp4" &
f -f lavfi -i "$(src 24 640x360 black 1)" -c:v libx264 -preset ultrafast -g 12 "$d/dark.mp4" &
f -f lavfi -i "$(src 20 640x360 green 0)" -pix_fmt yuv420p10le -c:v libx265 -preset ultrafast -x265-params log-level=error:keyint=12 -tag:v hvc1 "$d/ten.mp4" &
wait
f -f lavfi -i "$(src 20 426x240 green 0)" -c:v libvpx-vp9 -deadline realtime -cpu-used 8 -g 12 "$d/vp9.webm" &
f -f lavfi -i "$(src 16 1280x720 green 0),noise=alls=18:allf=t" -c:v libx264 -preset ultrafast -b:v 6M -g 12 "$d/wide.mkv" &
f -f lavfi -i "$(src 20 640x360 green 0)" -c:v mpeg4 -q:v 5 -g 24 "$d/old.avi" &
f -f lavfi -i "$(src 24 640x360 green 0)" -t 4 -c:v libx264 -preset ultrafast -g 12 -f mpegts "$d/piece.ts" &
wait
f -f lavfi -i "color=red:s=3840x2160:r=1:d=1" -c:v libx264 -preset ultrafast "$d/huge.mp4"
echo "<html><body>Not found</body></html>" > "$d/page.html"
