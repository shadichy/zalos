#!/bin/bash
# Build Android (aarch64) static/shared libs for zalos, termux-packages style.
# NDK r30, API 26. Output prefix: /opt/zalos-android-sysroot
set -euo pipefail

NDK=/opt/android-ndk
API=26
HOST=aarch64-linux-android
TC=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
PREFIX=${PREFIX:-/opt/zalos-android-sysroot}
SRC=${SRC:-/opt/libsrc}
JOBS=$(nproc)

# ---- bootstrap: fetch sources and helper files if not already present ----
mkdir -p "$SRC"
cd "$SRC"
fetch() { # fetch <output-name> <url>
  if [ -f "$1" ]; then return 0; fi
  echo "fetching $1"
  curl -fL --retry 3 -o "$1" "$2"
}
fetch openssl-3.6.5.tar.gz https://www.openssl.org/source/openssl-3.6.5.tar.gz
fetch zlib-1.4.tar.xz https://zlib.net/zlib-1.4.tar.xz
fetch xz-5.8.5.tar.xz https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.xz
fetch v1.6.0.tar.gz https://github.com/facebook/zstd/releases/download/v1.6.0/zstd-1.6.0.tar.gz
fetch v2.7.0.tar.gz https://github.com/cisco/openh264/archive/refs/tags/v2.7.0.tar.gz
fetch opus-1.6.1.tar.gz https://downloads.xiph.org/releases/opus/opus-1.6.1.tar.gz
fetch ffmpeg-8.1.tar.xz https://ffmpeg.org/releases/ffmpeg-8.1.tar.xz
mkdir -p /opt/termux-packages/packages/openssl
curl -fL --retry 3 -o /opt/termux-packages/packages/openssl/Configurations-15-android.conf.patch \
  https://raw.githubusercontent.com/termux/termux-packages/master/packages/openssl/Configurations-15-android.conf.patch
if [ ! -f /opt/ndk-aarch64-meson.ini ]; then
  cat > /opt/ndk-aarch64-meson.ini <<EOF2
[binaries]
c = '$TC/aarch64-linux-android${API}-clang'
cpp = '$TC/aarch64-linux-android${API}-clang++'
ar = '$TC/llvm-ar'
strip = '$TC/llvm-strip'
pkg-config = 'pkg-config'

[host_machine]
system = 'android'
cpu_family = 'aarch64'
cpu = 'aarch64'
endian = 'little'

[properties]
needs_exe_wrapper = true

[built-in options]
c_args = ['-fPIC', '-DNO_SYSLOG']
cpp_args = ['-fPIC', '-DNO_SYSLOG']
EOF2
fi

export CC=$TC/${HOST}${API}-clang
export CXX=$TC/${HOST}${API}-clang++
export AR=$TC/llvm-ar
export RANLIB=$TC/llvm-ranlib
export STRIP=$TC/llvm-strip
export LD=$TC/ld
export PATH=$TC:$PATH
export CFLAGS="-fPIC -march=armv8-a+crc -DNO_SYSLOG"
export CXXFLAGS="$CFLAGS"
mkdir -p $PREFIX

cd $SRC

echo "=== openssl 3.6.5 (shared + static, termux patches) ==="
rm -rf openssl-3.6.5 && tar xf openssl-3.6.5.tar.gz
cd openssl-3.6.5
patch -p1 --silent < /opt/termux-packages/packages/openssl/Configurations-15-android.conf.patch
perl -pi -e 's@/etc/entropy@/data/data/dev.cpfriend1721994.zalos/files/etc/entropy@' include/crypto/rand.h
./Configure android-arm64 \
  --prefix=$PREFIX --openssldir=$PREFIX/etc/tls \
  shared zlib-dynamic no-ssl no-hw no-srp no-tests enable-tls1_3 >/dev/null
make -j$JOBS >/dev/null 2>&1
make install_sw >/dev/null 2>&1
# Android reserves libssl.so/libcrypto.so for the system stubs; Qt searches
# libssl_3.so/libcrypto_3.so. Real files get the _3 names, plain names stay as
# symlink shims for find_package/pkg-config only (see packaging/android/BUNDLED-LIBS.md).
mv $PREFIX/lib/libcrypto.so.3 $PREFIX/lib/libcrypto_3.so
mv $PREFIX/lib/libssl.so.3 $PREFIX/lib/libssl_3.so
rm -f $PREFIX/lib/libcrypto.so $PREFIX/lib/libssl.so
patchelf --set-soname libcrypto_3.so $PREFIX/lib/libcrypto_3.so
patchelf --set-soname libssl_3.so $PREFIX/lib/libssl_3.so
patchelf --replace-needed libcrypto.so.3 libcrypto_3.so $PREFIX/lib/libssl_3.so
ln -sf libcrypto_3.so $PREFIX/lib/libcrypto.so
ln -sf libssl_3.so $PREFIX/lib/libssl.so
# full wels headers (meson installs only codec_api.h/codec_ver.h)
cp $SRC/openh264-2.7.0/codec/api/wels/*.h $PREFIX/include/wels/ 2>/dev/null || true
cd ..

echo "=== zlib 1.4 (static) ==="
rm -rf zlib-1.4 && tar xf zlib-1.4.tar.xz
cd zlib-1.4
CHOST=$HOST ./configure --static --prefix=$PREFIX >/dev/null
make -j$JOBS >/dev/null 2>&1
make install >/dev/null 2>&1
cd ..

echo "=== liblzma 5.8.5 (static) ==="
rm -rf xz-5.8.5 && tar xf xz-5.8.5.tar.xz
cd xz-5.8.5
./configure --host=$HOST --prefix=$PREFIX --enable-static --disable-shared \
  --enable-sandbox=no --disable-scripts --disable-xz --disable-xzdec --disable-lzmadec \
  --disable-lzmainfo --disable-lzma-links >/dev/null 2>&1
make -j$JOBS >/dev/null 2>&1
make install >/dev/null 2>&1
cd ..

echo "=== zstd 1.6.0 (static) ==="
rm -rf zstd-1.6.0 && tar xf v1.6.0.tar.gz
cd zstd-1.6.0/build/cmake
cmake -B out -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-$API \
  -DCMAKE_INSTALL_PREFIX=$PREFIX \
  -DZSTD_BUILD_SHARED=OFF -DZSTD_BUILD_STATIC=ON -DZSTD_BUILD_PROGRAMS=OFF \
  -DZSTD_BUILD_TESTS=OFF -DZSTD_BUILD_CONTRIB=OFF -DZSTD_LZMA_SUPPORT=OFF \
  -DZSTD_ZLIB_SUPPORT=OFF >/dev/null
ninja -C out >/dev/null
ninja -C out install >/dev/null
cd ../..

echo "=== openh264 2.7.0 (static, meson) ==="
cd $SRC
rm -rf openh264-2.7.0 && tar xf v2.7.0.tar.gz
cd openh264-2.7.0
meson setup build --cross-file /opt/ndk-aarch64-meson.ini \
  --prefix=$PREFIX -Dtests=disabled -Ddefault_library=both >/dev/null
ninja -C build >/dev/null
ninja -C build install >/dev/null

echo "=== opus 1.6.1 (static) ==="
cd $SRC
rm -rf opus-1.6.1 && tar xf opus-1.6.1.tar.gz
cd opus-1.6.1
./configure --host=$HOST --prefix=$PREFIX --with-pic \
  --disable-shared --enable-static --disable-doc --disable-extra-programs >/dev/null 2>&1
make -j$JOBS >/dev/null 2>&1
make install >/dev/null 2>&1

echo "=== ffmpeg 8.1 (shared; upstream dlopens the libs) ==="
cd $SRC
rm -rf ffmpeg-8.1 && tar xf ffmpeg-8.1.tar.xz
cd ffmpeg-8.1
./configure \
  --prefix=$PREFIX \
  --target-os=android \
  --arch=aarch64 \
  --cpu=armv8-a \
  --enable-cross-compile \
  --cc="$CC" --cxx="$CXX" --ar="$AR" --ranlib="$RANLIB" --strip="$STRIP" --nm="$TC/llvm-nm" \
  --sysroot=$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot \
  --extra-cflags="-fPIC -O2 -DANDROID" \
  --extra-ldflags="-Wl,-z,max-page-size=16384" \
  --enable-shared --disable-static \
  --enable-gpl --enable-version3 \
  --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-network \
  --disable-everything \
  --enable-protocol=file,http,https,tcp,tls \
  --enable-demuxer=mov,matroska,mp3,aac,wav,ogg,flac,image2,mjpeg,png_pipe,webp_pipe,flv,avi,mpegts,hls \
  --enable-decoder=aac,mp3,h264,hevc,vp8,vp9,av1,opus,flac,vorbis,pcm_s16le,pcm_s16be,pcm_u8,pcm_f32le,gif,mjpeg,png,webp,theora,wmav2,ac3,eac3 \
  --enable-encoder=aac,libopus \
  --enable-muxer=mp4,matroska,adts,ogg,mp3,wav,image2,mjpeg,flac \
  --enable-parser=aac,h264,hevc,vp9,opus,flac,mpeg4video,mjpeg,png \
  --enable-filter=null,aresample,anull,scale,volume,format,copy \
  --enable-swresample --enable-swscale \
  --enable-zlib >/dev/null 2>&1
make -j$JOBS >/dev/null 2>&1
make install >/dev/null 2>&1

echo "=== done ==="
ls -la $PREFIX/lib $PREFIX/lib/pkgconfig 2>/dev/null | head -40
