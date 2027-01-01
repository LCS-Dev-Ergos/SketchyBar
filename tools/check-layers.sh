#!/usr/bin/env bash
#
# Checks that the folders of src/ depend on each other in one direction: a file
# includes headers of its own folder and of those listed before it. The files
# directly in src/ connect the layers and may include all of them.
#
# usage: tools/check-layers.sh

set -euo pipefail

cd "$(dirname "$0")/../src"

layers=(base platform ipc render providers core protocol)

status=0
above=("${layers[@]}")
for layer in "${layers[@]}"; do
	above=("${above[@]:1}")
	((${#above[@]})) || break
	pattern=$(IFS='|' && echo "${above[*]}")
	if grep -nE "^#(include|import) \"($pattern)/" "$layer"/*; then
		status=1
	fi
done

for folder in */; do
	if [[ " ${layers[*]} " != *" ${folder%/} "* ]]; then
		echo "src/$folder is not a layer"
		status=1
	fi
done

if ((status)); then
	echo "error: a layer depends on one above it" >&2
	exit 1
fi
echo "layers: ${layers[*]}"
