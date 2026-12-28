#!/bin/sh
# Makes the .inc files that the player is built with. Run it after each change here; it needs glslangValidator.
cd "$(dirname "$0")" || exit 1
for shader in whole.vert source.frag down.frag; do
	glslangValidator --quiet -V --target-env vulkan1.3 -x -o "${shader%.*}.inc" "$shader" || exit 1
done
