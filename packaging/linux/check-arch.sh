#!/usr/bin/env bash
# Run inside a fresh archlinux:base container in release CI.
set -euo pipefail

pacman -Syu --noconfirm --needed gcc libglvnd dbus

package_dir=$(mktemp -d)
tar -xzf /packages/M++-linux-x86_64.tar.gz -C "$package_dir"
cd "$package_dir/mplusplus"
test -x ./mplusplus
ldd ./mplusplus
env -u MPP_RUNTIME_INCLUDE_DIR CXX=g++ \
  XDG_CACHE_HOME="$package_dir/cache" XDG_CONFIG_HOME="$package_dir/config" \
  ./mplusplus --check-package
