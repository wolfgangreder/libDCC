# Build environment for libDCC: Microchip AVR-GCC with the device packs, CMake,
# Ninja and Python. Build and publish: see docker/README.md
FROM debian:trixie-slim AS download

ARG TOOLCHAIN=4.0.0.52
ARG TOOLCHAIN_SHA256=cc8682bb15f26428597499bf6e120832624a25b1062034a49fe0c77e4731cd33
ARG ATMEGA_DFP=3.5.296
ARG ATMEGA_DFP_SHA256=24fcfbd446bfa3259965c299b42da32a677a4349aed79e201768ee9035ed9bde
ARG AVR_DX_DFP=2.6.303
ARG AVR_DX_DFP_SHA256=c26eb5e02a308a37a696dafe8b23371af9c5e9cba63f0ba433143b6a81729917

RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates curl unzip

WORKDIR /tmp/download
RUN set -e; \
    curl -fsSLo toolchain.tar.gz https://ww1.microchip.com/downloads/aemDocuments/documents/DEV/ProductDocuments/SoftwareTools/avr8-gnu-toolchain-${TOOLCHAIN}-linux.any.x86_64.tar.gz; \
    echo "${TOOLCHAIN_SHA256}  toolchain.tar.gz" | sha256sum -c; \
    mkdir -p /opt/microchip/avr8-gnu-toolchain; \
    tar -xzf toolchain.tar.gz -C /opt/microchip/avr8-gnu-toolchain --strip-components=1 --no-same-owner; \
    cd /opt/microchip/avr8-gnu-toolchain; \
    rm -rf doc info man

# Of the packs only what the compiler needs
RUN set -e; \
    pack() { \
        curl -fsSLo pack.zip "https://packs.download.microchip.com/Microchip.$1.$2.atpack"; \
        echo "$3  pack.zip" | sha256sum -c; \
        rm -rf pack; unzip -q pack.zip -d pack; \
        mkdir -p "/opt/microchip/packs/$1/$2"; \
        cd pack; \
        for f in gcc include LICENSE.txt; do \
            if [ -e "$f" ]; then mv "$f" "/opt/microchip/packs/$1/$2/"; fi; \
        done; \
        cd ..; \
    }; \
    pack ATmega_DFP "${ATMEGA_DFP}" "${ATMEGA_DFP_SHA256}"; \
    pack AVR-Dx_DFP "${AVR_DX_DFP}" "${AVR_DX_DFP_SHA256}"; \
    chmod -R a+rX /opt/microchip

FROM debian:trixie-slim

LABEL org.opencontainers.image.title="AVR toolchain" \
      org.opencontainers.image.description="Microchip AVR-GCC 15.1.0 (toolchain 4.0.0) with ATmega and AVR Dx device packs, CMake and Ninja" \
      org.opencontainers.image.source="https://github.com/wolfgangreder/libDCC"

RUN apt-get update \
    && apt-get install -y --no-install-recommends ca-certificates cmake git make ninja-build python3 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=download /opt/microchip /opt/microchip

ENV AVR_TOOLCHAIN=/opt/microchip/avr8-gnu-toolchain \
    AVR_PACKS=/opt/microchip/packs \
    PATH=/opt/microchip/avr8-gnu-toolchain/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

WORKDIR /work
