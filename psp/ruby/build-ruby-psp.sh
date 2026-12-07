#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO="${REPO:-$(cd "$SCRIPT_DIR/../.." && pwd)}"

export PSPDEV="${PSPDEV:-$HOME/pspdev}"
export PATH="$PSPDEV/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

WORK="${WORK:-$HOME/psp-work}"
SRC="$WORK/src/ruby-3.1.3"
BUILD="$WORK/build-ruby-3.1-psp"
PREFIX="${RUBY_PSP_PREFIX:-$WORK/ruby-3.1-psp-install}"

if [ ! -d "$SRC" ]; then
  echo "Downloading Ruby 3.1.3 source tarball..."
  mkdir -p "$WORK/src"
  TARBALL="$WORK/src/ruby-3.1.3.tar.gz"
  curl -fL "https://cache.ruby-lang.org/pub/ruby/3.1/ruby-3.1.3.tar.gz" -o "$TARBALL"
  tar -xzf "$TARBALL" -C "$WORK/src"
  rm -f "$TARBALL"
fi

# 1. Install our MIPS32 coroutine backend into the Ruby source tree
mkdir -p "$SRC/coroutine/mips32"
cp -f "$REPO/psp/ruby/coroutine/mips32/Context.h" "$SRC/coroutine/mips32/Context.h"
cp -f "$REPO/psp/ruby/coroutine/mips32/Context.S" "$SRC/coroutine/mips32/Context.S"

# 1.5 Apply PSP source patches
python3 "$REPO/psp/ruby/patch-ruby-psp.py" "$SRC"

# 2. Build tiny PSP POSIX compat archive (dup2, etc.)
mkdir -p "$BUILD"
psp-gcc -O2 -G0 -I"$PSPDEV/psp/include" -I"$PSPDEV/psp/sdk/include" -DPSP -D__PSP__ -c "$REPO/psp/ruby/psp_ruby_compat.c" -o "$WORK/psp_ruby_compat.o"
psp-ar rcs "$WORK/libpsp_ruby_compat.a" "$WORK/psp_ruby_compat.o"

# 3. Configure (skip if Makefile already exists unless --reconfigure)
if [ "${1:-}" = "--reconfigure" ]; then
  rm -rf "$BUILD"
fi
mkdir -p "$BUILD"
cd "$BUILD"

PSP_INC="-I$REPO/psp/ruby/include -I$PSPDEV/psp/include -I$PSPDEV/psp/sdk/include"
PSP_LIB="-L$WORK -L$PSPDEV/lib -L$PSPDEV/psp/lib -L$PSPDEV/psp/sdk/lib"
PSP_SYS_LIBS="-lpsp_ruby_compat -lpthread -lpthreadglue -latomic -lm -lpspdebug -lpspdisplay -lpspge -lpspctrl -lpspsdk -lc -lpspnet -lpspnet_inet -lpspnet_apctl -lpspnet_resolver -lpsprtc -lpsputility -lpspuser -lpspkernel"

# Ensure poll.h is visible in existing build dirs too
cp -f "$REPO/psp/ruby/include/poll.h" "$BUILD/poll.h"

if [ ! -f Makefile ]; then
"$SRC/configure" \
    --host=mipsel-sony-psp \
    --prefix="$PREFIX" \
    --with-baseruby="$(which ruby)" \
    --with-coroutine=mips32 \
    --disable-shared \
    --enable-static \
    --with-static-linked-ext \
    --disable-install-doc \
    --disable-rubygems \
    --disable-jit-support \
    --without-gmp \
    --with-ext=zlib,stringio,strscan,digest,digest/md5,digest/sha1,digest/sha2,json/generator,json/parser,date,etc,pathname,monitor,objspace,cgi/escape,psych,continuation,rbconfig/sizeof \
    --with-out-ext=bigdecimal,-test-*,openssl,readline,dbm,gdbm,fiddle,pty,syslog,socket,io/*,win32*,sdbm,nkf,ripper,racc/*,coverage,debug*,rbs* \
    CC="psp-gcc" \
    CXX="psp-g++" \
    AS="psp-as" \
    AR="psp-ar" \
    RANLIB="psp-ranlib" \
    NM="psp-nm" \
    OBJCOPY="psp-objcopy" \
    OBJDUMP="psp-objdump" \
    STRIP="psp-strip" \
    PKG_CONFIG="psp-pkg-config" \
    CFLAGS="-std=gnu11 -O2 -G0 $PSP_INC -DPSP -D__PSP__ -D_PSP_FW_VERSION=600" \
    CXXFLAGS="-std=gnu++14 -O2 -G0 $PSP_INC -DPSP -D__PSP__ -D_PSP_FW_VERSION=600" \
    CPPFLAGS="$PSP_INC -DPSP -D__PSP__ -D_PSP_FW_VERSION=600" \
    LDFLAGS="$PSP_LIB -Wl,-zmax-page-size=128" \
    LIBS="$PSP_SYS_LIBS" \
    ac_cv_func_memcmp_working=yes \
    ac_cv_func_fork=no \
    ac_cv_func_vfork=no \
    ac_cv_func_mmap=no \
    ac_cv_func_munmap=no \
    ac_cv_func_mprotect=no \
    ac_cv_func_madvise=no \
    ac_cv_func_sigaltstack=no \
    ac_cv_func_sigaction=no \
    ac_cv_func_getrlimit=no \
    ac_cv_func_setrlimit=no \
    ac_cv_func_getpwuid_r=no \
    ac_cv_func_getpwnam_r=no \
    ac_cv_func_dlopen=no \
    ac_cv_func_flock=no \
    ac_cv_func_ioctl=no \
    ac_cv_func_pipe=no \
    ac_cv_func_pipe2=no \
    ac_cv_func_chroot=no \
    ac_cv_func_crypt=no \
    ac_cv_func_crypt_r=no \
    ac_cv_header_crypt_h=no \
    ac_cv_header_sys_mman_h=no \
    ac_cv_header_sys_resource_h=no \
    ac_cv_func___builtin_setjmp=no \
    ac_cv_func_setpgrp_void=yes \
    ac_cv_sizeof_voidp=4 \
    ac_cv_sizeof_long=4 \
    ac_cv_sizeof_long_long=8 \
    rb_cv_gcc_atomic_builtins=yes \
    rb_cv_gcc_sync_builtins=no \
    rb_cv_binary_elf=yes \
    rb_cv_negative_time_t=no \
    rb_cv_stack_grow_dir=-1 \
    CCDLFLAGS=""
fi

# PSP uses -mabi=eabi which forbids -fPIC; strip it from generated Makefile/rbconfig.rb
sed -i 's/-fPIC//g' Makefile rbconfig.rb enc.mk 2>/dev/null || true
sed -i 's/,bigdecimal//g; s/--with-out-ext=-test-/--with-out-ext=bigdecimal,-test-/g' Makefile 2>/dev/null || true
rm -rf ext/bigdecimal exts.mk ext/configure-ext.mk

make -j"$(nproc)" CCDLFLAGS="" PKG_CONFIG=pkg-config
make install-local CCDLFLAGS="" PKG_CONFIG=pkg-config
# Copy arch-specific headers (e.g. mipsel-psp/ruby/config.h) skipped by install-local
if [ -d .ext/include ]; then
  cp -rf .ext/include/* "$PREFIX/include/ruby-3.1.0/"
fi
# Archive extinit.o, encinit.o, enc libs, and all static ext .a files for clean linking
mkdir -p "$PREFIX/lib/ruby-psp-exts"
rm -f "$PREFIX/lib/ruby-psp-exts/"*.a
psp-ar rcs "$PREFIX/lib/extinit.a" ext/extinit.o
psp-ar rcs "$PREFIX/lib/encinit.a" enc/encinit.o
cp -f enc/libenc.a "$PREFIX/lib/libenc.a"
cp -f enc/libtrans.a "$PREFIX/lib/libtrans.a"
cp -f "$WORK/libpsp_ruby_compat.a" "$PREFIX/lib/libpsp_ruby_compat.a"
cp -f "$REPO/psp/ruby/include/poll.h" "$PREFIX/include/poll.h"
find ext -name '*.a' -exec cp -f {} "$PREFIX/lib/ruby-psp-exts/" \;
echo "=== Installed Ruby 3.1.3 PSP static libs ==="
ls -lh "$PREFIX/lib"/*.a "$PREFIX/lib/ruby-psp-exts"/*.a
echo "Ruby 3.1.3 PSP build complete in $PREFIX"
