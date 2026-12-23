FROM ubuntu:26.04@sha256:d66b366dac61b575bee2aef07e9c26e8070096fbe84a3d4d3eb0da069b5d76db
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates clang cmake curl dbus git g++ grim libadwaita-1-dev libfontconfig-dev \
    libgirepository-2.0-dev libgstreamer-plugins-base1.0-dev libgtk-4-dev libnode-dev libsecret-1-dev \
    libvte-2.91-gtk4-dev libvulkan-dev libwayland-dev libwebkitgtk-6.0-dev \
    libx11-dev libxcb1-dev libxkbcommon-dev mesa-vulkan-drivers ninja-build patch \
    pkg-config python3 rsync sway wayland-protocols fonts-dejavu-core xz-utils \
    && rm -rf /var/lib/apt/lists/*
