#!/bin/sh
# Builds a small music library that covers the awkward cases. Usage: make_fixtures.sh DIR
set -e
d="$1"; mkdir -p "$d/Alpha/First" "$d/Beta" "$d/Edge" "$d/ref"
ff() { ffmpeg -nostdin -v error -y "$@"; }
sine() { echo "sine=frequency=$1:sample_rate=$2:duration=$3"; }

ff -f lavfi -i "$(sine 440 44100 6)" -ac 2 -b:a 192k -metadata title="Opening" -metadata artist="Alpha" -metadata album="First" -metadata track=1/3 "$d/Alpha/First/01.mp3"
ff -f lavfi -i "$(sine 550 44100 5)" -ac 2 -q:a 4 -metadata title="Middle" -metadata artist="Alpha" -metadata album="First" -metadata track=2 "$d/Alpha/First/02.mp3"
ff -f lavfi -i "$(sine 660 44100 4)" -ac 2 -b:a 128k -id3v2_version 3 -metadata title="Señorita Café" -metadata artist="Alpha" -metadata album="First" -metadata track=10 "$d/Alpha/First/10.mp3"
ff -f lavfi -i "$(sine 330 48000 4)" -ac 2 -b:a 320k -id3v2_version 3 -metadata title="月亮代表我的心" -metadata artist="鄧麗君" -metadata album="Greatest Hits" -metadata track=1 "$d/Beta/moon.mp3"
ff -f lavfi -i "$(sine 220 22050 4)" -ac 1 -b:a 64k -id3v2_version 4 -metadata title="A Very Long Song Title That Cannot Possibly Fit Across The Screen" -metadata artist="Beta" -metadata album="Greatest Hits" "$d/Edge/long.mp3"
ff -f lavfi -i "$(sine 220 8000 3)" -ac 1 -b:a 16k "$d/Edge/No Tags Here.MP3"
# Cover art, so the ID3 tag is much bigger than the read buffer.
ff -f lavfi -i color=red:s=900x900,noise=alls=80 -frames:v 1 "$d/ref/art.jpg"
ff -f lavfi -i "$(sine 880 44100 3)" -i "$d/ref/art.jpg" -map 0 -map 1 -c:v copy -ac 2 -b:a 128k -metadata title="With Art" -metadata artist="Beta" -metadata album="Art" "$d/Edge/art.mp3"
head -c 60000 /dev/urandom > "$d/Edge/garbage.mp3"
: > "$d/Edge/empty.mp3"
head -c 30000 "$d/Alpha/First/01.mp3" > "$d/Edge/truncated.mp3"
echo junk > "$d/Edge/._01.mp3"

# Reference PCM, to check decoding and gapless trimming.
ff -i "$d/Alpha/First/01.mp3" -f s16le "$d/ref/01.raw"
ff -i "$d/Alpha/First/02.mp3" -f s16le "$d/ref/02.raw"
