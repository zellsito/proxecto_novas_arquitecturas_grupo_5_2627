#!/usr/bin/env bash
# ==============================================================================
# Sincroniza ./pi-iot hacia la Raspberry Pi (excluyendo node_modules).
# Uso:
#   ./lucianosalgado/scripts/deploy-pi.sh        # Solo sincroniza archivos
#   ./lucianosalgado/scripts/deploy-pi.sh --up   # Sincroniza y ejecuta docker compose up -d en la Pi
# ==============================================================================
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
PI_USER="${PI_USER:-pi-iot}"
PI_HOST="${PI_HOST:-192.168.1.137}"
PI_PASS="${PI_PASS:-pi-iot}"
RUN_UP=false

if [ "${1:-}" = "--up" ]; then
    RUN_UP=true
fi

# Helper temporal para pasar la contraseña a OpenSSH sin requerir sshpass
ASKPASS_SCRIPT=$(mktemp)
trap 'rm -f "$ASKPASS_SCRIPT"' EXIT
cat <<EOF > "$ASKPASS_SCRIPT"
#!/usr/bin/env sh
printf '%s\n' '$PI_PASS'
EOF
chmod 700 "$ASKPASS_SCRIPT"

export SSH_ASKPASS="$ASKPASS_SCRIPT"
export SSH_ASKPASS_REQUIRE=force
export DISPLAY="${DISPLAY:-:0}"

SSH_OPTS=(-o StrictHostKeyChecking=accept-new -o PubkeyAuthentication=no)

# Si Docker creó ~/pi-iot/settings.js o mosquitto.conf como directorio vacío, limpiarlo antes de rsync
ssh "${SSH_OPTS[@]}" "${PI_USER}@${PI_HOST}" \
    "if [ -d ~/pi-iot/settings.js ]; then echo '$PI_PASS' | sudo -S rm -rf ~/pi-iot/settings.js; fi; if [ -d ~/pi-iot/mosquitto/config/mosquitto.conf ]; then echo '$PI_PASS' | sudo -S rm -rf ~/pi-iot/mosquitto/config/mosquitto.conf; fi" </dev/null

echo "[*] Sincronizando pi-iot -> ${PI_USER}@${PI_HOST}:~/ ..."
rsync -avz \
    --exclude='node_modules' \
    -e "ssh -o StrictHostKeyChecking=accept-new -o PubkeyAuthentication=no" \
    "$REPO_ROOT/pi-iot" \
    "${PI_USER}@${PI_HOST}:~/" </dev/null

echo "[✓] Sincronización completada."

if [ "$RUN_UP" = true ]; then
    echo "[*] Levantando docker compose en la Pi..."
    ssh "${SSH_OPTS[@]}" "${PI_USER}@${PI_HOST}" \
        "cd ~/pi-iot && echo '$PI_PASS' | sudo -S docker compose up -d --build && echo '$PI_PASS' | sudo -S docker restart bunkeros-nodered" </dev/null
    echo "[✓] Stack levantado en http://${PI_HOST}/"
fi
