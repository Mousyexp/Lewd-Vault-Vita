#!/bin/sh
# hls_media.sh DIR: a video in pieces as sites send them, hls_p.m3u8 and hls_p0.ts..., its sound apart, hls_s.m3u8 and
# hls_s0.ts...: 12 seconds, each picture's number on it as player_media.sh's have it, a beep every second.
# (made one by one, so the sound's told to begin where one run of both would have it: the pictures' first is held back by two)
set -e
d=$1
ffmpeg -v error -nostdin -y -f lavfi -i "color=s=26x2:r=30:d=12,geq=lum='if(mod(floor(N/pow(2,floor(X/2))),2),235,16)':cb=128:cr=128,scale=338:180:flags=neighbor,format=yuv420p" \
  -c:v libx264 -preset veryfast -bf 2 -x264-params scenecut=0 -g 60 -f hls -hls_time 2 -hls_list_size 0 -hls_segment_filename "$d/hls_p%d.ts" "$d/hls_p.m3u8" &
ffmpeg -v error -nostdin -y -f lavfi -i "aevalsrc='0.5*sin(2*PI*1000*t)*lt(mod(t,1),0.1)':s=48000:d=12" \
  -c:a aac -b:a 96k -output_ts_offset 0.0667 -f hls -hls_time 3 -hls_list_size 0 -hls_segment_filename "$d/hls_s%d.ts" "$d/hls_s.m3u8" &
# (and a long one, hls_l.m3u8, all in one: a minute, 15 MB or so)
ffmpeg -v error -nostdin -y -f lavfi -i "testsrc2=s=640x360:r=30:d=60,noise=alls=40:allf=t,format=yuv420p" -f lavfi -i "sine=440:r=48000:d=60" \
  -c:v libx264 -preset ultrafast -b:v 2M -maxrate 2M -bufsize 2M -x264-params scenecut=0 -g 60 -c:a aac -b:a 64k \
  -f hls -hls_time 2 -hls_list_size 0 -hls_segment_filename "$d/hls_l%d.ts" "$d/hls_l.m3u8" &
wait
