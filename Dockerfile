# Build image for retriobox-wiiu.rpx. Both images are pinned by digest (see
# README.md for the tags they were pulled as and the dates). amd64 only: on an
# arm64 Mac, build and run with --platform linux/amd64 (build.sh does).
FROM ghcr.io/wiiu-env/devkitppc@sha256:68785e7d75b070b0aea03272b61f36dd2fddfda4f442cdf0e27b168bd36a09fb

# libmocha's headers and libmocha.a, the way wiiu-env projects add it.
COPY --from=ghcr.io/wiiu-env/libmocha@sha256:286a7890b237a2914c576d74d3744a11457ea088bf1c0177683d2147c287accf /artifacts $DEVKITPRO

WORKDIR /project
