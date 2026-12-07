#!/usr/bin/env bash
set -euo pipefail

export PSPDEV="$HOME/pspdev"
export PATH="$PSPDEV/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin"

if ! grep -q 'PSPDEV=' ~/.bashrc; then
  cat <<'EOF' >> ~/.bashrc

export PSPDEV="$HOME/pspdev"
export PATH="$PSPDEV/bin:$PATH"
EOF
fi

echo "=== Toolchain ==="
psp-gcc --version | head -n 2
psp-g++ --version | head -n 2
psp-config --pspdev-path

echo "=== Installed psp-pacman packages ==="
psp-pacman -Q || true

echo "=== pkgconfig ==="
ls -1 "$PSPDEV/psp/lib/pkgconfig" || true
