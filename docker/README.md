# Docker image

Build environment for libDCC, also used by the [GitHub workflow](../.github/workflows/build.yml):
[`wolfgangreder/at.or.reder.avr-toolchain`](https://hub.docker.com/r/wolfgangreder/at.or.reder.avr-toolchain), linux/amd64.

| Content | Version |
|---|---|
| Microchip AVR 8-bit GNU Toolchain (AVR-GCC 15.1.0) | 4.0.0.52 |
| ATmega_DFP | 3.5.296 |
| AVR-Dx_DFP | 2.6.303 |
| Debian with CMake, Ninja, make, Python 3, git | trixie |

The packs contain only the files for the compiler. `AVR_TOOLCHAIN` and `AVR_PACKS` are set. There is no PC compiler, so the PC tests do not run in it.

## Build libDCC in it

In the project folder:

```sh
docker run --rm -u "$(id -u):$(id -g)" -v "$PWD:/work" \
    wolfgangreder/at.or.reder.avr-toolchain:4.0.0.52 scripts/build-all.sh
```

Folders in `build/` belong either to the image or to your local toolchain. After a change between them, delete `build/<device>` before calling `cmake` yourself; `build-all.sh` does what is needed.

## New version

The tag is the version of the AVR toolchain in the image (`TOOLCHAIN` in the Dockerfile). For a new toolchain or pack, change version and SHA-256 at the top of the [Dockerfile](Dockerfile), then:

```sh
docker build -t wolfgangreder/at.or.reder.avr-toolchain:<tag> docker
docker push wolfgangreder/at.or.reder.avr-toolchain:<tag>
docker tag wolfgangreder/at.or.reder.avr-toolchain:<tag> wolfgangreder/at.or.reder.avr-toolchain:latest
docker push wolfgangreder/at.or.reder.avr-toolchain:latest
```

Use a new tag for every change, for example `4.0.0.52-1`. `latest` is the newest image; the workflow uses it, so test a new image with `build-all.sh` before you push `latest`.

## Licences

The toolchain is under the GPL (AVR-LibC: BSD) and comes unchanged from [Microchip](https://www.microchip.com/en-us/tools-resources/develop/microchip-studio/gcc-compilers), only its documentation is removed. The device packs are under the Apache licence or Microchip's BSD-style licence, see the files.
