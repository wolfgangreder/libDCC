#!/bin/sh
# Downloads the documents listed in doc/README.md into doc/pdf/.
# Files that already exist are kept.
cd "$(dirname "$0")" && mkdir -p pdf || exit 1

for n in 210 211 212 213 214 216 217 218 225 227; do
    echo "https://normen.railcommunity.de/RCN-$n.pdf"
done > pdf/urls.txt
# the lines with a check mark that contain a link
sed -n 's/.*(\(https[^)]*\.pdf\)).*✓.*/\1/p' README.md >> pdf/urls.txt

failed=0
while read -r url; do
    file=pdf/$(basename "$url")
    [ -s "$file" ] && continue
    if curl -fsSL -m 120 -o "$file.part" "$url"; then
        mv "$file.part" "$file"
        echo "$file"
    else
        rm -f "$file.part"
        echo "failed: $url" >&2
        failed=1
    fi
done < pdf/urls.txt
exit $failed
