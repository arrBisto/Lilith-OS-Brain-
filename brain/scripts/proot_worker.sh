#!/usr/bin/env bash
set -euo pipefail

# Persistent Proot Kali Worker Daemon + Warm SymPy/SciPy/Z3/gmpy2 Maths Daemon
# Start once inside Proot: proot-distro login kali -- bash /opt/lilith/scripts/proot_worker.sh
SOCK_PATH="/tmp/lilith_proot_worker.sock"
MATH_SOCK="/tmp/lilith_maths_daemon.sock"
rm -f "$SOCK_PATH" "$MATH_SOCK"

if [ -f "/opt/lilith/scripts/proot_maths_daemon.py" ]; then
  python3 /opt/lilith/scripts/proot_maths_daemon.py >/tmp/lilith_maths.log 2>&1 &
fi

echo "Starting Lilith persistent Proot worker on $SOCK_PATH..."
exec socat UNIX-LISTEN:"$SOCK_PATH",fork,reuseaddr EXEC:"/bin/bash -s"
