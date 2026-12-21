# Wine to run the original 32-bit game, a virtual X screen, and ImageMagick to take its pictures.
FROM debian:bookworm-slim
RUN dpkg --add-architecture i386 && apt-get update && apt-get install -y --no-install-recommends wine wine32:i386 xvfb xauth imagemagick && rm -rf /var/lib/apt/lists/*
