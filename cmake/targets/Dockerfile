# Compilers for the targets this machine cannot build by itself. scripts/recompile.sh builds one stage per target.
FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e AS base
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates cmake curl make ninja-build python3 && rm -rf /var/lib/apt/lists/*

FROM base AS raspberrypi
RUN dpkg --add-architecture arm64 && apt-get update \
 && apt-get install -y --no-install-recommends gcc-aarch64-linux-gnu libc6-dev-arm64-cross libsdl2-dev:arm64 qemu-user && rm -rf /var/lib/apt/lists/*

FROM base AS windows
RUN apt-get update && apt-get install -y --no-install-recommends gcc-mingw-w64-x86-64-posix binutils-mingw-w64-x86-64 && rm -rf /var/lib/apt/lists/*
RUN curl -fsSLo /tmp/sdl.tgz https://github.com/libsdl-org/SDL/releases/download/release-2.30.0/SDL2-devel-2.30.0-mingw.tar.gz \
 && echo "d44bd8cd869219f43634a898d7735d0c92d4b2cca129f709dc8b98402b36d5f3  /tmp/sdl.tgz" | sha256sum -c \
 && tar -xzf /tmp/sdl.tgz -C /opt && rm /tmp/sdl.tgz

# The TV's C library crashes under qemu, so tests run on Debian's for the same ARM ABI, unpacked in /opt/armel.
FROM base AS webos
RUN dpkg --add-architecture armel && apt-get update && apt-get install -y --no-install-recommends binutils file qemu-user \
 && cd /tmp && apt-get download libc6:armel libgcc-s1:armel && for f in *_armel.deb; do dpkg -x "$f" /opt/armel; done && rm -rf *.deb /var/lib/apt/lists/*
RUN curl -fsSLo /tmp/sdk.tgz https://github.com/openlgtv/buildroot-nc4/releases/download/2026.11-webos/arm-webos-linux-gnueabi_sdk-buildroot-x86_64.tar.gz \
 && echo "6037927d651a0ee7721337af5ee23f015cde5cfac298cd457db9d5f3df6c56f6  /tmp/sdk.tgz" | sha256sum -c \
 && mkdir /opt/webos && tar -xzf /tmp/sdk.tgz -C /opt/webos --strip-components=1 && rm /tmp/sdk.tgz && /opt/webos/relocate-sdk.sh
ENV WEBOS_SDK=/opt/webos

FROM base AS macos
RUN apt-get update && apt-get install -y --no-install-recommends p7zip-full python3-pip && rm -rf /var/lib/apt/lists/*
RUN echo "ziglang==0.14.1 --hash=sha256:6eb9d4d759b292c83810dbee2e9e8e3fbfbf01d864e6e9811bae711fd74e1c2f" > /tmp/zig.txt \
 && pip install --break-system-packages --no-cache-dir --require-hashes -r /tmp/zig.txt
RUN curl -fsSLo /tmp/sdl.dmg https://github.com/libsdl-org/SDL/releases/download/release-2.30.0/SDL2-2.30.0.dmg \
 && echo "eb4263ebea6d91332de5ebc40dca2d623b66b5b34e287b0b2d7a3db7731bafca  /tmp/sdl.dmg" | sha256sum -c \
 && mkdir /tmp/sdl && (cd /tmp/sdl && 7z x -y /tmp/sdl.dmg >/dev/null || true) \
 && mv "$(find /tmp/sdl -type d -name SDL2.framework | head -1)" /opt/SDL2.framework && rm -rf /tmp/sdl /tmp/sdl.dmg
RUN mkdir /opt/zig-macos && cd /opt/zig-macos \
 && printf '#!/bin/sh\nexec python3 -m ziglang cc -target aarch64-macos.11.0 "$@"\n' > cc \
 && printf '#!/bin/sh\nexec python3 -m ziglang ar "$@"\n' > ar && printf '#!/bin/sh\nexec python3 -m ziglang ranlib "$@"\n' > ranlib && chmod +x * \
 && mkdir -p /opt/sdl2/include && ln -s /opt/SDL2.framework/Versions/A/SDL2 /opt/sdl2/libSDL2.dylib && ln -s /opt/SDL2.framework/Headers /opt/sdl2/include/SDL2 \
 && printf 'add_library(SDL2::SDL2 SHARED IMPORTED)\nset_target_properties(SDL2::SDL2 PROPERTIES IMPORTED_LOCATION /opt/sdl2/libSDL2.dylib INTERFACE_INCLUDE_DIRECTORIES "/opt/sdl2/include/SDL2;/opt/sdl2/include")\n' > /opt/sdl2/sdl2-config.cmake

FROM devkitpro/devkita64@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282 AS switch

FROM emscripten/emsdk@sha256:b65cf3fb6a6737d45401458342164e1e5a1f20b5917bc4dc6c445bae6a0f10c1 AS wasm
RUN embuilder build sdl2 sdl2-mt && chmod -R a+rwX /emsdk/upstream/emscripten/cache
