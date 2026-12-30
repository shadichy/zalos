# Bundled Android libs — build & naming contract

All third-party libs for the Android build are prebuilt once into a sysroot
prefix (`ZALOS_ANDROID_PREFIX`, default `/opt/zalos-android-sysroot`) with the
NDK + termux-packages patches, then linked/bundled from there. Never rebuild
them per app build in CI; they are inputs.

## Layout (what lives in the sysroot)

    lib/
      libssl_3.so        real file, SONAME libssl_3.so, NEEDED libcrypto_3.so
      libcrypto_3.so     real file, SONAME libcrypto_3.so
      libssl.so -> libssl_3.so      (symlink shim, link-time only)
      libcrypto.so -> libcrypto_3.so (symlink shim, link-time only)
      libssl.a, libcrypto.a         (static, for the app's own OpenSSL::Crypto link)
      libz.a, liblzma.a, libzstd.a, libopenh264.a, libopus.a (static)
      pkgconfig/*.pc

The `libssl.so`/`libcrypto.so` symlinks exist only so `find_package(OpenSSL)`
and pkg-config resolve at configure time. They must never be bundled into the
APK.

## Why the `_3` names are mandatory (do not "fix" this back)

- Android reserves `libssl.so`/`libcrypto.so` as NDK public libs: `dlopen` of
  those names from an app namespace is intercepted and resolves to the system
  stub, which is inaccessible → `qt.tlsbackend.ossl: Failed to load
  libssl/libcrypto` and zero network traffic (QR login never loads).
- Qt's OpenSSL backend searches (among others) `libssl_3.so`/`libcrypto_3.so`,
  which are NOT reserved, so the bundled copies load from the APK lib dir.
- Therefore: real files + SONAMEs carry the `_3` suffix; the plain names are
  symlink shims for build-time discovery only. `QT_ANDROID_EXTRA_LIBS` must
  point at the `_3` files.

## Build recipe (one-time, termux-packages style)

`/opt/build-android-libs.sh` (NDK r30, API 26, aarch64):

- openssl 3.6.5 — termux `Configurations-15-android.conf.patch`; shared+static.
  After install: rename to `_3` names, set SONAMEs and the NEEDED entry with
  patchelf, keep `.so` symlinks.
- zlib 1.4 — static, `-fPIC -march=armv8-a+crc` (termux flags).
- xz/liblzma 5.8.5 — static, `--enable-sandbox=no`, tools disabled.
- zstd 1.6.0 — static via cmake, programs/contrib/tests off.
- openh264 2.7.0 — static via meson; **copy the full `codec/api/wels/*.h` into
  `include/wels/`** (meson installs only `codec_api.h`+`codec_ver.h`, which
  breaks `h264_codec.cpp`).
- opus 1.6.1 (from `engines/zcall-cpp/third_party/opus`) — static, PIC, passed
  to the engine build as `ZALOS_OPUS_PREBUILT_LIB` (the in-tree ExternalProject
  reconfigure is unreliable under the NDK toolchain in CI).

Configure (app):

    qt-cmake -B build-android -S . -G Ninja \
      -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
      -DQT_HOST_PATH=<host-qt-prefix> \
      -DZALOS_OPUS_PREBUILT_LIB=$PREFIX/lib/libopus.a \
      -DCMAKE_FIND_ROOT_PATH="$PREFIX;<qt-android-prefix>" \
      -DBUILD_TESTING=OFF
    # plus PKG_CONFIG_PATH=$PREFIX/lib/pkgconfig

For armeabi-v7a add a second sysroot pass with the armv7 triple and build both
ABIs; the CI matrix mirrors this document.
