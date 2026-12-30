#!/bin/sh
# Makes the .inc files that the headset's face is built with. Run it after each change here; it needs glslangValidator.
cd "$(dirname "$0")" || exit 1
for shader in dot eye plane ray test; do
	glslangValidator --quiet -V --target-env vulkan1.3 -x -o "$shader.inc" "$shader.frag" || exit 1
done
for shader in vert frag; do
	glslangValidator --quiet -V --target-env vulkan1.3 -x -o "hand-$shader.inc" "hand.$shader" || exit 1
done
