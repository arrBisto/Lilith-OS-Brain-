#!/usr/bin/env bash
set -euo pipefail

# Persistent Proot Kali Worker Daemon
# Start once inside Proot: proot-distro login kali -- bash /opt/lilith/scripts/proot_worker.sh
SOCK_PATH="/tmp/lilith_proot_worker.sock"
rm -f "$SOCK_PATH"

echo "Starting Lilith persistent Proot worker on $SOCK_PATH..."
exec socat UNIX-LISTEN:"$SOCK_PATH",fork,reuseaddr EXEC:"/bin/bash -s"
