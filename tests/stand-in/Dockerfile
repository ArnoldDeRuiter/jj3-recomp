# The compiler for the stand-in, on machines without one.
FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc-mingw-w64-i686 && rm -rf /var/lib/apt/lists/*
