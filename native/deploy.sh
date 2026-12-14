#!/usr/bin/env bash
set -euo pipefail

# Build, test, cross-compile, package, install, elevate, grant ACG, and launch
# webos-in-c on a rooted LG webOS 25 TV over SSH.
#
# Usage:
#   TV_HOST=192.168.1.50 ./native/deploy.sh
#   TV_HOST=192.168.1.50 SSH_KEY=~/.ssh/id_ed25519 ./native/deploy.sh

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"

TV_HOST="${TV_HOST:?Set TV_HOST to your TV LAN IP, e.g. TV_HOST=192.168.1.50 ./native/deploy.sh}"
TV_USER="${TV_USER:-root}"
SSH_KEY="${SSH_KEY:-}"
APP_ID="com.webosinc.launcher"
SVC_ID="com.webosinc.launcher.service"
REMOTE_IPK="/tmp/${APP_ID}.ipk"

SSH_OPTS=(-o BatchMode=yes -o StrictHostKeyChecking=accept-new)
if [[ -n "$SSH_KEY" ]]; then
  SSH_OPTS+=(-i "$SSH_KEY")
fi

echo "==> Running native unit tests and cross-compiling webOS binary..."
make -C "$SCRIPT_DIR" test webos

STAGE_DIR="$SCRIPT_DIR/build/stage"
DIST_DIR="$SCRIPT_DIR/build/dist"
rm -rf "$STAGE_DIR" "$DIST_DIR"
mkdir -p "$STAGE_DIR" "$DIST_DIR"

cp "$SCRIPT_DIR/appinfo.json" "$STAGE_DIR/"
cp "$SCRIPT_DIR/build/webos/webosinc" "$STAGE_DIR/webosinc"
chmod +x "$STAGE_DIR/webosinc"
cp -R "$SCRIPT_DIR/assets" "$STAGE_DIR/assets"

echo "==> Packaging native .ipk (with service/)..."
ares-package "$STAGE_DIR" "$REPO_ROOT/service" -o "$DIST_DIR"

shopt -s nullglob
IPK_FILES=("$DIST_DIR"/${APP_ID}_*.ipk)
IPK_FILE="${IPK_FILES[0]:-}"
if [[ -z "$IPK_FILE" || ! -f "$IPK_FILE" ]]; then
  echo "Error: packaged .ipk not found in $DIST_DIR" >&2
  exit 1
fi
echo "==> Packaged: $IPK_FILE"

echo "==> Copying .ipk to ${TV_USER}@${TV_HOST}:${REMOTE_IPK}..."
scp "${SSH_OPTS[@]}" "$IPK_FILE" "${TV_USER}@${TV_HOST}:${REMOTE_IPK}"

echo "==> Installing ${APP_ID} on TV..."
ssh "${SSH_OPTS[@]}" "${TV_USER}@${TV_HOST}" "
  rm -f /tmp/webosinc_install.log
  luna-send -i luna://com.webos.appInstallService/dev/install '{\"id\":\"${APP_ID}\",\"ipkUrl\":\"${REMOTE_IPK}\",\"subscribe\":true}' > /tmp/webosinc_install.log 2>&1 &
  LUNA_PID=\$!
  status=1
  for i in 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16 17 18 19 20; do
    if grep -q '\"installed\"' /tmp/webosinc_install.log 2>/dev/null; then
      status=0
      break
    fi
    if grep -qE '\"errorCode\"|\"FAILED\"' /tmp/webosinc_install.log 2>/dev/null; then
      status=1
      break
    fi
    sleep 1
  done
  kill \$LUNA_PID 2>/dev/null || true
  tail -n 3 /tmp/webosinc_install.log
  rm -f /tmp/webosinc_install.log '${REMOTE_IPK}'
  exit \$status
"

echo "==> Elevating ${SVC_ID} and granting direct SAM launch ACG to ${APP_ID}..."
ssh "${SSH_OPTS[@]}" "${TV_USER}@${TV_HOST}" "
  /media/developer/apps/usr/palm/services/org.webosbrew.hbchannel.service/elevate-service '${SVC_ID}' '${APP_ID}'
  APP_PERM='/var/luna-service2-dev/client-permissions.d/${APP_ID}.app.json'
  printf '{\"%s\":[\"public\",\"applications\",\"%s.group\"],\"%s-*\":[\"public\",\"applications\",\"%s.group\"]}\n' \
    '${APP_ID}' '${SVC_ID}' '${APP_ID}' '${SVC_ID}' > \"\$APP_PERM\"
  ls-control scan-services >/dev/null 2>&1 || true
  for p in \$(ps -eo pid,comm,args | awk -v svc='${SVC_ID}' '\$2 ~ /^node/ && index(\$0, svc) { print \$1 }'); do
    kill \$p 2>/dev/null || true
  done
"

echo "==> Pre-syncing TMDB backdrop cache into app sandbox..."
ssh "${SSH_OPTS[@]}" "${TV_USER}@${TV_HOST}" "
  APP_CACHE='/media/developer/apps/usr/palm/applications/${APP_ID}/assets/cache'
  mkdir -p \"\$APP_CACHE\"
  chmod 755 \"\$APP_CACHE\"
  if [ -d /var/lib/webosbrew/webosinc-cache ]; then
    cp -f /var/lib/webosbrew/webosinc-cache/*.jpg \"\$APP_CACHE/\" 2>/dev/null || true
    cp -f /var/lib/webosbrew/webosinc-cache/catalog.json \"\$APP_CACHE/catalog.json\" 2>/dev/null || true
    chmod 644 \"\$APP_CACHE\"/* 2>/dev/null || true
  fi
  luna-send -n 1 luna://${SVC_ID}/backdrops '{}' >/dev/null 2>&1 || true
"

echo "==> Launching ${APP_ID} on TV..."
ssh "${SSH_OPTS[@]}" "${TV_USER}@${TV_HOST}" "
  luna-send -n 1 luna://com.webos.applicationManager/launch '{\"id\":\"${APP_ID}\"}'
"

echo "==> Done! webos-in-c is live on ${TV_HOST}."
