#!/bin/sh
set -eu

output_dir=$1
source_dir=${2:-$1}

if version=$(git -C "$source_dir" describe --tags --long --match 'bcu_[0-9]*' 2>/dev/null); then
    :
elif [ -n "${CI_BUILD_VERSION:-}" ]; then
    version=$CI_BUILD_VERSION
elif revision=$(git -C "$source_dir" rev-parse --short HEAD 2>/dev/null); then
    version="bcu_0.0.0-0-g$revision"
else
    version=bcu_0.0.0
fi

printf '#define GIT_VERSION "%s"\n' "$version" > "$output_dir/version.h"
