#!/usr/bin/env bash
# ==============================================================================
# Script genérico para montar / desmontar una o múltiples placas USB
# (Arduino, nRF, ESP32, etc.) en WSL usando usbipd-win.
#
# - Nunca hace detach de dispositivos ya montados (solo con -d/--detach).
# - Soporta múltiples dispositivos a la vez en modo vigilancia (por defecto)
#   o en modo una sola vez (-1).
# ==============================================================================
set -euo pipefail

DEFAULT_PATTERN="1366:|J-Link|nRF|2341:|2a03:|Arduino|Genuino|1a86:|CH340|CH341|10c4:|CP210|0403:|FTDI|FT232|067b:|PL2303|303a:|Espressif|0483:|ST-Link|USB[- ]?Serial|UART|COM[0-9]+"

ACTION="attach"
WATCH=true
INTERVAL="1.5"
TARGETS=()

usage() {
    cat <<'EOF'
Uso: mount.sh [opciones] [busid|filtro ...]

Por defecto vigila y mantiene montados TODOS los dispositivos coincidentes
(uno o varios a la vez), reconectándolos automáticamente si se reinician o
se enchufan nuevos, sin desmontar nunca los que ya están montados.

Opciones:
  -1, --once           Monta una sola vez y termina (sin quedar vigilando)
  -a, --auto, --watch  Modo vigilancia continua (comportamiento por defecto)
  -i, --interval SEG   Intervalo de comprobación en segundos (por defecto: 1.5)
  -d, --detach         Desmonta dispositivo(s) de WSL y los devuelve a Windows
  -l, --list           Lista los dispositivos USB conectados en Windows
  -h, --help           Muestra esta ayuda

Ejemplos:
  mount.sh                 # Vigila y mantiene montadas todas las placas (ESP32, Arduino, etc.)
  mount.sh 4-3 4-4         # Vigila y mantiene montados los BUSIDs 4-3 y 4-4 a la vez
  mount.sh espressif       # Vigila y mantiene montados los dispositivos que coincidan
  mount.sh -1              # Monta una sola vez todas las placas detectadas y sale
  mount.sh -1 4-3 4-4      # Monta una sola vez 4-3 y 4-4 sin tocar los ya montados
  mount.sh -d              # Desmonta dispositivos montados (pregunta si hay varios)
  mount.sh -d 4-3          # Desmonta el BUSID 4-3
  mount.sh -l              # Lista los dispositivos USB en Windows
EOF
}

show_ports() {
    shopt -s nullglob
    local ports=(/dev/ttyACM* /dev/ttyUSB*)
    shopt -u nullglob
    if [ "${#ports[@]}" -gt 0 ]; then
        echo "    Puertos serie disponibles:"
        ls -l "${ports[@]}" | sed 's/^/      /'
    else
        echo "    (Aún sin /dev/ttyACM* o /dev/ttyUSB*)"
    fi
}

check_dialout() {
    if ! id -nG | grep -qw dialout; then
        echo ""
        echo "[!] Tu usuario ($USER) no está en el grupo 'dialout'. Para evitar errores de permisos corré:"
        echo "    sudo usermod -aG dialout $USER"
        echo "    (y reiniciá la sesión de WSL)"
    fi
}

is_busid() {
    [[ "$1" =~ ^[0-9]+-[0-9]+(\.[0-9]+)*$ ]]
}

get_connected() {
    usbipd.exe list < /dev/null 2>/dev/null | tr -d '\r' | grep -E '^[0-9]+-[0-9]+' || true
}

filter_matches() {
    local connected="$1"
    if [ "${#TARGETS[@]}" -eq 0 ]; then
        printf '%s\n' "$connected" | grep -iE -- "$DEFAULT_PATTERN" || true
        return
    fi

    local all_busids=true
    for t in "${TARGETS[@]}"; do
        if ! is_busid "$t"; then
            all_busids=false
            break
        fi
    done

    if [ "$all_busids" = true ]; then
        local regex="^("
        local first=true
        for t in "${TARGETS[@]}"; do
            local escaped="${t//./\\.}"
            if [ "$first" = true ]; then
                regex+="$escaped"
                first=false
            else
                regex+="|$escaped"
            fi
        done
        regex+=")[[:space:]]"
        printf '%s\n' "$connected" | grep -E -- "$regex" || true
    else
        local pattern=""
        for t in "${TARGETS[@]}"; do
            if [ -z "$pattern" ]; then
                pattern="$t"
            else
                pattern+="|$t"
            fi
        done
        printf '%s\n' "$connected" | grep -iE -- "$pattern" || true
    fi
}

get_state() {
    local line="$1"
    if [[ "$line" =~ [[:space:]]Attached[[:space:]]*$ ]]; then
        echo "Attached"
    elif [[ "$line" =~ [[:space:]]Not\ shared[[:space:]]*$ ]]; then
        echo "Not shared"
    elif [[ "$line" =~ [[:space:]]Shared[[:space:]]*$ ]]; then
        echo "Shared"
    else
        echo "Unknown"
    fi
}

bind_device() {
    local busid="$1"
    if command -v powershell.exe >/dev/null 2>&1; then
        echo "[*] El dispositivo $busid está 'Not shared'. Solicitando UAC en Windows para 'usbipd bind'..."
        powershell.exe -NoProfile -Command "Start-Process usbipd -ArgumentList 'bind --busid ${busid}' -Verb RunAs -Wait" < /dev/null || true
    else
        echo "[!] El dispositivo $busid está 'Not shared'. Abrí PowerShell como Administrador en Windows y corré:"
        echo "    usbipd bind --busid $busid"
        return 1
    fi
}

while [ $# -gt 0 ]; do
    case "$1" in
        detach|-d|--detach)
            ACTION="detach"
            ;;
        -a|--auto|--watch)
            WATCH=true
            ;;
        -1|--once)
            WATCH=false
            ;;
        -i|--interval)
            shift
            if [ $# -eq 0 ]; then
                echo "[!] Falta el valor para --interval."
                exit 1
            fi
            INTERVAL="$1"
            ;;
        list|-l|--list)
            ACTION="list"
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        -*)
            echo "[!] Opción desconocida: $1"
            usage
            exit 1
            ;;
        *)
            TARGETS+=("$1")
            ;;
    esac
    shift
done

if ! command -v usbipd.exe >/dev/null 2>&1; then
    echo "[!] No se encontró 'usbipd.exe'. Instalá usbipd-win en Windows primero."
    exit 1
fi

if [ "$ACTION" = "list" ]; then
    usbipd.exe list < /dev/null | tr -d '\r'
    exit 0
fi

# ------------------------------------------------------------------------------
# Acción: DETACH (solo cuando el usuario lo pide explícitamente)
# ------------------------------------------------------------------------------
if [ "$ACTION" = "detach" ]; then
    CONNECTED=$(get_connected)
    if [ -z "$CONNECTED" ]; then
        echo "[!] No se detectaron dispositivos USB conectados en Windows."
        exit 1
    fi

    MATCHES=$(filter_matches "$CONNECTED")
    ATTACHED_MATCHES=$(printf '%s\n' "$MATCHES" | grep -E '[[:space:]]Attached[[:space:]]*$' || true)

    if [ -z "$ATTACHED_MATCHES" ]; then
        echo "[i] No hay dispositivos coincidentes montados actualmente en WSL."
        exit 0
    fi

    mapfile -t LINES <<< "$ATTACHED_MATCHES"

    TO_DETACH=()
    if [ "${#TARGETS[@]}" -gt 0 ] || [ "${#LINES[@]}" -eq 1 ]; then
        TO_DETACH=("${LINES[@]}")
    elif [ -t 0 ]; then
        echo "[i] Dispositivos montados actualmente en WSL:"
        for i in "${!LINES[@]}"; do
            printf "  [%d] %s\n" "$((i + 1))" "${LINES[$i]}"
        done
        echo "  [a] Todos"
        read -rp "Elegí un número (1-${#LINES[@]}) o 'a' para todos: " CHOICE
        if [[ "$CHOICE" =~ ^[aA]$ ]]; then
            TO_DETACH=("${LINES[@]}")
        elif [[ "$CHOICE" =~ ^[0-9]+$ ]] && [ "$CHOICE" -ge 1 ] && [ "$CHOICE" -le "${#LINES[@]}" ]; then
            TO_DETACH=("${LINES[$((CHOICE - 1))]}")
        else
            echo "[!] Selección inválida."
            exit 1
        fi
    else
        echo "[!] Hay múltiples dispositivos montados. Especificá el BUSID:"
        printf '%s\n' "${LINES[@]}"
        exit 1
    fi

    for line in "${TO_DETACH[@]}"; do
        busid=$(awk '{print $1}' <<< "$line")
        echo "[*] Desmontando $busid de WSL..."
        if usbipd.exe detach --busid "$busid" < /dev/null; then
            sleep 0.5
            local_after=$(get_connected | grep -E "^${busid//./\\.}[[:space:]]" | head -n 1 || true)
            if [[ "$local_after" =~ [[:space:]]Attached[[:space:]]*$ ]]; then
                echo "[!] $busid se volvió a montar solo inmediatamente."
                echo "    Tenés otro proceso 'usbipd --auto-attach' o 'mount.sh' corriendo en otra terminal o en Windows."
            else
                echo "[✓] $busid devuelto a Windows."
            fi
        else
            echo "[!] Falló 'usbipd.exe detach --busid $busid'."
        fi
    done
    exit 0
fi

# ------------------------------------------------------------------------------
# Acción: ATTACH (una vez o en modo vigilancia continua, sin hacer detach nunca)
# ------------------------------------------------------------------------------
declare -A LAST_STATE=()
declare -A BIND_TRIED=()
declare -A EVER_ATTACHED=()

process_cycle() {
    local connected
    connected=$(get_connected)
    local matches=""
    if [ -n "$connected" ]; then
        matches=$(filter_matches "$connected")
    fi

    declare -A SEEN_NOW=()
    local any_matched=false
    local any_attached_now=false

    if [ -n "$matches" ]; then
        while IFS= read -r line; do
            [ -z "$line" ] && continue
            any_matched=true
            local busid state prev_state
            busid=$(awk '{print $1}' <<< "$line")
            state=$(get_state "$line")
            prev_state="${LAST_STATE[$busid]:-}"
            SEEN_NOW["$busid"]=1

            if [ "$state" = "Attached" ]; then
                if [ "$prev_state" != "Attached" ]; then
                    echo "[✓] $busid ya estaba montado en WSL (sin tocar): $line"
                    LAST_STATE["$busid"]="Attached"
                    EVER_ATTACHED["$busid"]=1
                    any_attached_now=true
                fi
                continue
            fi

            if [ "$state" = "Not shared" ]; then
                if [ -z "${BIND_TRIED[$busid]:-}" ]; then
                    BIND_TRIED["$busid"]=1
                    bind_device "$busid" || true
                    # Re-comprobar estado tras bind
                    local updated
                    updated=$(get_connected | grep -E "^${busid//./\\.}[[:space:]]" | head -n 1 || true)
                    if [ -n "$updated" ]; then
                        state=$(get_state "$updated")
                        line="$updated"
                    fi
                else
                    if [ "$prev_state" != "Not shared" ]; then
                        echo "[!] $busid sigue en 'Not shared'. Ejecutá en PowerShell (Admin): usbipd bind --busid $busid"
                        LAST_STATE["$busid"]="Not shared"
                    fi
                    continue
                fi
            fi

            if [ "$state" = "Shared" ]; then
                if [ -n "${EVER_ATTACHED[$busid]:-}" ]; then
                    echo "[↻] Reconectando $busid a WSL: $line"
                else
                    echo "[*] Montando $busid a WSL: $line"
                fi

                if usbipd.exe attach --wsl --busid "$busid" < /dev/null >/dev/null 2>&1; then
                    echo "[✓] $busid montado correctamente en WSL."
                    LAST_STATE["$busid"]="Attached"
                    EVER_ATTACHED["$busid"]=1
                    any_attached_now=true
                else
                    if [ "$prev_state" != "AttachFailed" ]; then
                        echo "[!] No se pudo montar $busid (reintentando...)."
                        LAST_STATE["$busid"]="AttachFailed"
                    fi
                fi
            fi
        done <<< "$matches"
    fi

    # Detectar dispositivos que se desconectaron temporalmente (ej: reinicio/flasheo)
    for busid in "${!LAST_STATE[@]}"; do
        if [ -z "${SEEN_NOW[$busid]:-}" ] && [ "${LAST_STATE[$busid]}" != "Disconnected" ]; then
            echo "[i] $busid desconectado (esperando a que vuelva para reconectar)..."
            LAST_STATE["$busid"]="Disconnected"
        fi
    done

    if [ "$any_attached_now" = true ]; then
        sleep 1
        show_ports
    fi

    if [ "$any_matched" = true ]; then
        return 0
    else
        return 1
    fi
}

check_dialout

if [ "$WATCH" = false ]; then
    if ! process_cycle; then
        echo "[!] No se detectó ningún dispositivo coincidente conectado en Windows."
        echo ""
        echo "Dispositivos conectados en Windows:"
        usbipd.exe list < /dev/null | tr -d '\r'
        echo ""
        echo "Tip: pasá uno o varios BUSIDs (ej: $0 -1 4-3 4-4) o una palabra clave (ej: $0 -1 espressif)."
        exit 1
    fi
    exit 0
fi

cleanup_watch() {
    echo ""
    echo "[i] Vigilancia detenida. Los dispositivos siguen montados en WSL (usá '$0 -d' para desmontar)."
    exit 0
}
trap cleanup_watch INT TERM

if [ "${#TARGETS[@]}" -gt 0 ]; then
    echo "[*] Vigilando dispositivos (${TARGETS[*]}) cada ${INTERVAL}s sin desmontar nada (Ctrl+C para salir)..."
else
    echo "[*] Vigilando todas las placas USB cada ${INTERVAL}s sin desmontar nada (Ctrl+C para salir)..."
fi

WAITING_MSG_SHOWN=false
while true; do
    if process_cycle; then
        WAITING_MSG_SHOWN=false
    else
        if [ "$WAITING_MSG_SHOWN" = false ] && [ "${#LAST_STATE[@]}" -eq 0 ]; then
            echo "[i] Esperando a que se conecte algún dispositivo USB coincidente..."
            WAITING_MSG_SHOWN=true
        fi
    fi
    sleep "$INTERVAL"
done
