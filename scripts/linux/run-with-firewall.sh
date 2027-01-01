#!/usr/bin/env bash
# Wrapper that opens LAN-scoped ufw rules before launching GHostDMI and reliably
# closes them on EXIT, INT, or TERM. The GHostDMI daemon itself stays unprivileged.
#
# Usage:
#   run-with-firewall.sh [firewall options...] -- /path/to/ghostdmi [ghostdmi args...]
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FW_SCRIPT="${SCRIPT_DIR}/ghostdmi-firewall.sh"

FW_ARGS=()
DOWN_ARGS=()
DRY_RUN=0
FW_HTTP_PORT=""
FW_HTTPS_PORT=""
FW_UDP_RANGE=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --)
            shift
            break
            ;;
        --comment)
            [[ $# -ge 2 ]] || { echo "run-with-firewall: --comment requires a value" >&2; exit 1; }
            FW_ARGS+=("$1" "$2")
            DOWN_ARGS+=("$1" "$2")
            shift 2
            ;;
        --dry-run)
            DRY_RUN=1
            FW_ARGS+=("$1")
            DOWN_ARGS+=("$1")
            shift
            ;;
        --allow-non-rfc1918)
            FW_ARGS+=("$1")
            shift
            ;;
        --subnet)
            [[ $# -ge 2 ]] || { echo "run-with-firewall: $1 requires a value" >&2; exit 1; }
            FW_ARGS+=("$1" "$2")
            shift 2
            ;;
        --http-port)
            [[ $# -ge 2 ]] || { echo "run-with-firewall: $1 requires a value" >&2; exit 1; }
            FW_HTTP_PORT="$2"
            shift 2
            ;;
        --https-port)
            [[ $# -ge 2 ]] || { echo "run-with-firewall: $1 requires a value" >&2; exit 1; }
            FW_HTTPS_PORT="$2"
            shift 2
            ;;
        --udp-range)
            [[ $# -ge 2 ]] || { echo "run-with-firewall: $1 requires a value" >&2; exit 1; }
            FW_UDP_RANGE="$2"
            shift 2
            ;;
        -h|--help)
            echo "Usage: run-with-firewall.sh [--subnet CIDR] [--http-port P] [--https-port P] [--udp-range B:E] [--comment TAG] [--dry-run] -- <binary> [args...]"
            exit 0
            ;;
        *)
            echo "run-with-firewall: unexpected argument '$1' (separate binary with '--')" >&2
            exit 1
            ;;
    esac
done

if [[ $# -eq 0 ]]; then
    if [[ -x "${SCRIPT_DIR}/../../build/linux-release/ghostdmi" ]]; then
        set -- "${SCRIPT_DIR}/../../build/linux-release/ghostdmi"
    else
        echo "run-with-firewall: missing daemon binary; pass '-- /path/to/ghostdmi'" >&2
        exit 1
    fi
fi

# Inspect daemon args so ufw opens the exact ports GHostDMI binds to (no port mismatch).
DAEMON_ARGS=("$@")
DAEMON_HTTP_PORT=""
DAEMON_HTTPS_PORT=""
DAEMON_RTC_BEGIN=""
DAEMON_RTC_END=""
DAEMON_ALLOW_NON_LAN=0
for (( i=1; i<${#DAEMON_ARGS[@]}; ++i )); do
    case "${DAEMON_ARGS[i]}" in
        --allow-non-lan)
            DAEMON_ALLOW_NON_LAN=1
            ;;
        --http-port)
            (( i + 1 < ${#DAEMON_ARGS[@]} )) && DAEMON_HTTP_PORT="${DAEMON_ARGS[i+1]}"
            ;;
        --https-port)
            (( i + 1 < ${#DAEMON_ARGS[@]} )) && DAEMON_HTTPS_PORT="${DAEMON_ARGS[i+1]}"
            ;;
        --rtc-port-begin)
            (( i + 1 < ${#DAEMON_ARGS[@]} )) && DAEMON_RTC_BEGIN="${DAEMON_ARGS[i+1]}"
            ;;
        --rtc-port-end)
            (( i + 1 < ${#DAEMON_ARGS[@]} )) && DAEMON_RTC_END="${DAEMON_ARGS[i+1]}"
            ;;
    esac
done

pick_free_tcp_port() {
    local requested="$1"
    local forbidden="$2"
    if ! command -v python3 >/dev/null 2>&1; then
        echo "${requested}"
        return 0
    fi
    python3 - "$requested" "$forbidden" <<'PY'
import socket, sys
req = int(sys.argv[1])
forb = int(sys.argv[2])
def try_bind(p):
    s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        s.bind(("0.0.0.0", p))
        return s.getsockname()[1]
    except OSError:
        return 0
    finally:
        s.close()

if req != 0 and req != forb:
    p = try_bind(req)
    if p:
        print(p)
        sys.exit(0)
if req != 0:
    for off in range(1, 33):
        cand = req + off
        if cand <= 65535 and cand != forb:
            p = try_bind(cand)
            if p:
                print(p)
                sys.exit(0)
for _ in range(4):
    p = try_bind(0)
    if p and p != forb:
        print(p)
        sys.exit(0)
print(req)
PY
}

REQ_HTTP="${DAEMON_HTTP_PORT:-${FW_HTTP_PORT:-8080}}"
REQ_HTTPS="${DAEMON_HTTPS_PORT:-${FW_HTTPS_PORT:-8443}}"
CHOSEN_HTTP="$(pick_free_tcp_port "${REQ_HTTP}" 0)"
CHOSEN_HTTPS="$(pick_free_tcp_port "${REQ_HTTPS}" "${CHOSEN_HTTP}")"

if [[ "${CHOSEN_HTTP}" != "${REQ_HTTP}" && "${REQ_HTTP}" != "0" ]]; then
    echo "run-with-firewall: HTTP port ${REQ_HTTP} is busy; using port ${CHOSEN_HTTP}"
fi
if [[ "${CHOSEN_HTTPS}" != "${REQ_HTTPS}" && "${REQ_HTTPS}" != "0" ]]; then
    echo "run-with-firewall: HTTPS port ${REQ_HTTPS} is busy; using port ${CHOSEN_HTTPS}"
fi

if (( DAEMON_ALLOW_NON_LAN )); then
    FW_ARGS+=(--allow-non-rfc1918)
fi
FW_ARGS+=(--http-port "${CHOSEN_HTTP}" --https-port "${CHOSEN_HTTPS}")
if [[ -n "${FW_UDP_RANGE}" ]]; then
    FW_ARGS+=(--udp-range "${FW_UDP_RANGE}")
elif [[ -n "${DAEMON_RTC_BEGIN}" && -n "${DAEMON_RTC_END}" ]]; then
    FW_ARGS+=(--udp-range "${DAEMON_RTC_BEGIN}:${DAEMON_RTC_END}")
fi

# Pass chosen ports explicitly when daemon args didn't match so ufw and ghostdmi stay in sync.
FINAL_ARGS=("${DAEMON_ARGS[0]}")
SKIP_NEXT=0
for (( i=1; i<${#DAEMON_ARGS[@]}; ++i )); do
    if (( SKIP_NEXT )); then
        SKIP_NEXT=0
        continue
    fi
    case "${DAEMON_ARGS[i]}" in
        --http-port|--https-port)
            SKIP_NEXT=1
            ;;
        *)
            FINAL_ARGS+=("${DAEMON_ARGS[i]}")
            ;;
    esac
done
FINAL_ARGS+=(--http-port "${CHOSEN_HTTP}" --https-port "${CHOSEN_HTTPS}")
set -- "${FINAL_ARGS[@]}"

run_fw() {
    if (( DRY_RUN || EUID == 0 )); then
        "${FW_SCRIPT}" "$@"
    else
        sudo "${FW_SCRIPT}" "$@"
    fi
}

CLEANED_UP=0
cleanup() {
    local rc=$?
    if (( CLEANED_UP )); then
        return "${rc}"
    fi
    CLEANED_UP=1
    run_fw down "${DOWN_ARGS[@]}" || true
    return "${rc}"
}
trap cleanup EXIT INT TERM

run_fw up "${FW_ARGS[@]}"

# Run the daemon binary without elevated privileges.
if (( DRY_RUN )); then
    printf '[dry-run] exec %s\n' "$*"
else
    "$@"
fi
