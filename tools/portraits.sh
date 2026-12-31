#!/bin/bash
set -eu
cd "$(dirname "$0")/../assets/yoshino"
for i in 0 1 2; do
 case $i in
 0) area=426x865+0+0; size=168x260; box=164x258;;
 1) area=610x840+380+180; size=168x260; box=164x256;;
 2) area=536x525+1000+93; size=192x188; box=190x186;;
 esac
 convert source.png -fill white -stroke none -draw "$(case $i in
 0) echo 'rectangle 0,0 0,0';;
 1) echo 'polygon 0,0 426,0 426,834 380,886 0,886 rectangle 980,480 1000,570 rectangle 980,700 1000,850';;
 2) echo 'rectangle 990,490 1030,560';;
 esac)" -crop "$area" +repage -colorspace Gray -filter Lanczos -resize "$box" -gravity South -background white -extent "$size" -unsharp 0x0.65+1+0.02 -threshold 63% -depth 1 home_$i.png
 if [ "$i" = 0 ]; then
   # A's smile is much lighter than the coat; use a local threshold to preserve it.
   convert source.png -crop "$area" +repage -colorspace Gray -filter Lanczos -resize "$box" -gravity South -background white -extent "$size" +gravity -crop 12x9+73+75 +repage -threshold 92% /tmp/moedesk-mouth.png
   convert home_0.png /tmp/moedesk-mouth.png -gravity NorthWest -geometry +73+75 -compose Over -composite -fill black -draw "point 79,81" -depth 1 home_0.png
   rm -f /tmp/moedesk-mouth.png
 fi
 convert home_$i.png -negate -depth 1 gray:ART$i.BIN
done
