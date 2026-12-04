#!/usr/bin/env bash
set -euo pipefail

SOURCE="$HOME/Projects/00_Existing/Voxel_Game_Engine/GraphicsEngine/GraphicsEngine"
DEST="$(cd "$(dirname "$0")" && pwd)/voxel-renderer/third_party/stb_image"

if [[ ! -f "$SOURCE/stb_image.h" ]]; then
    echo "Could not find original stb_image.h at: $SOURCE/stb_image.h" >&2
    exit 1
fi

mkdir -p "$DEST"
cp "$SOURCE/stb_image.h" "$DEST/stb_image.h"
echo "Copied stb_image.h into: $DEST"
echo "The new project supplies its own stb_image.cpp implementation file."
