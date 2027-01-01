#!/usr/bin/env bash
# Manage LAN-scoped, comment-tagged ufw rules for GHostDMI without granting the
# daemon binary root privileges.
#
# Usage:
#   ghostdmi-firewall.sh up     [--subnet CIDR] [--http-port PORT] [--https-port PORT] [--udp-range BEGIN:END] [--comment TAG] [--dry-run]
#   ghostdmi-firewall.sh down   [--comment TAG] [--dry-run]
#   ghostdmi-firewall.sh status [--comment TAG] [--dry-run]
set -euo pipefail

HTTP_PORT=8080
HTTPS_PORT=8443
UDP_RANGE="50000:50031"
SUBNETS=()
COMMENT="GHOSTDMI-MANAGED"
ALLOW_NON_RFC1918=0
DRY_RUN=0
ACTION=""

usage() {
    cat <<'EOF'
Usage: ghostdmi-firewall.sh <up|down|status> [options]

Actions:
  up       Add LAN-scoped ufw allow rules tagged with the comment marker.
  down     Remove ONLY ufw rules tagged with the comment marker (never touches user rules).
  status   Show active ufw rules tagged with the comment marker.

Options:
  --subnet CIDR         RFC1918 IPv4 CIDR (repeatable for both LAN and Wi-Fi).
                        Auto-detects all active LAN/Wi-Fi RFC1918 subnets if omitted.
  --allow-non-rfc1918   Allow explicit/auto-detected non-RFC1918 local subnets (/16../32;
                        still refuses 0.0.0.0/0 and wildcard rules).
  --http-port PORT      TCP HTTP signaling port (default: 8080).
  --https-port PORT     TCP HTTPS/WSS signaling port (default: 8443).
  --udp-range BEG:END   WebRTC UDP port range (default: 50000:50031).
  --comment TAG         Rule tag comment (default: GHOSTDMI-MANAGED).
  --dry-run             Validate inputs and print ufw commands without executing them.
  -h, --help            Show this help message.
EOF
}

die() {
    echo "ghostdmi-firewall: error: $*" >&2
    exit 1
}

validate_port() {
    local name="$1"
    local val="$2"
    [[ "${val}" =~ ^[0-9]+$ ]] || die "${name} must be an integer port (got '${val}')"
    [[ "${val}" != 0* ]] || die "${name} must not have leading zeros (got '${val}')"
    (( val >= 1 && val <= 65535 )) || die "${name} must be in 1..65535 (got '${val}')"
}

validate_udp_range() {
    local range="$1"
    [[ "${range}" =~ ^([0-9]+):([0-9]+)$ ]] || die "udp-range must be BEGIN:END (got '${range}')"
    local begin="${BASH_REMATCH[1]}"
    local end="${BASH_REMATCH[2]}"
    validate_port "udp-range begin" "${begin}"
    validate_port "udp-range end" "${end}"
    (( begin <= end )) || die "udp-range begin (${begin}) must be <= end (${end})"
    UDP_BEGIN="${begin}"
    UDP_END="${end}"
}

validate_comment() {
    local tag="$1"
    [[ "${tag}" =~ ^[A-Za-z0-9._-]+$ ]] || die "comment tag must match [A-Za-z0-9._-]+ (got '${tag}')"
}

in_rfc1918_block() {
    local ip="$1"
    local block="$2"
    case "${block}" in
        10)  (( (ip & 0xFF000000) == 0x0A000000 )) ;;
        172) (( (ip & 0xFFF00000) == 0xAC100000 )) ;;
        192) (( (ip & 0xFFFF0000) == 0xC0A80000 )) ;;
        *)   return 1 ;;
    esac
}

validate_rfc1918_cidr() {
    local cidr="$1"
    if [[ "${cidr}" == "0.0.0.0/0" || "${cidr}" == "::/0" || "${cidr}" == "any" ]]; then
        die "refusing wildcard subnet '${cidr}'; only RFC1918 LAN CIDRs are allowed"
    fi
    if [[ ! "${cidr}" =~ ^([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})\.([0-9]{1,3})/([0-9]{1,2})$ ]]; then
        die "invalid IPv4 CIDR '${cidr}'"
    fi

    local o0="${BASH_REMATCH[1]}"
    local o1="${BASH_REMATCH[2]}"
    local o2="${BASH_REMATCH[3]}"
    local o3="${BASH_REMATCH[4]}"
    local prefix="${BASH_REMATCH[5]}"

    local oct
    for oct in "${o0}" "${o1}" "${o2}" "${o3}"; do
        if [[ ${#oct} -gt 1 && "${oct}" == 0* ]]; then
            die "invalid leading zero in CIDR '${cidr}'"
        fi
        (( oct >= 0 && oct <= 255 )) || die "octet out of range in CIDR '${cidr}'"
    done

    if [[ ${#prefix} -gt 1 && "${prefix}" == 0* ]]; then
        die "invalid leading zero in prefix length '${cidr}'"
    fi
    (( prefix >= 8 && prefix <= 32 )) || die "refusing prefix /${prefix} in '${cidr}'; must be /8../32 within RFC1918"

    local ip=$(( (10#${o0} << 24) | (10#${o1} << 16) | (10#${o2} << 8) | 10#${o3} ))
    local mask=0xFFFFFFFF
    if (( prefix < 32 )); then
        mask=$(( (0xFFFFFFFF << (32 - prefix)) & 0xFFFFFFFF ))
    fi

    if (( (ip & mask) != ip )); then
        die "CIDR '${cidr}' has non-canonical host bits set"
    fi

    local last_ip=$(( ip | (~mask & 0xFFFFFFFF) ))
    if (in_rfc1918_block "${ip}" 10 && in_rfc1918_block "${last_ip}" 10) ||
       (in_rfc1918_block "${ip}" 172 && in_rfc1918_block "${last_ip}" 172) ||
       (in_rfc1918_block "${ip}" 192 && in_rfc1918_block "${last_ip}" 192); then
        return 0
    fi

    if (( ALLOW_NON_RFC1918 )); then
        (( prefix >= 16 )) || die "refusing overly broad non-RFC1918 prefix /${prefix} in '${cidr}'; must be /16../32"
        return 0
    fi

    die "subnet '${cidr}' is not strictly within an RFC1918 private LAN range (10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16). Pass --allow-non-rfc1918 (or --allow-non-lan via run-with-firewall.sh) if this is your local Wi-Fi/campus network."
}

is_virtual_iface() {
    case "$1" in
        lo|docker*|veth*|br-*|virbr*|podman*|cni*|flannel*|calico*|zt*|tailscale*) return 0 ;;
        *) return 1 ;;
    esac
}

detect_lan_subnets() {
    command -v ip >/dev/null 2>&1 || die "'ip' command not found; pass --subnet explicitly"

    local -a found=()
    local cidr iface
    while read -r cidr iface; do
        [[ -n "${cidr}" && -n "${iface}" ]] || continue
        if is_virtual_iface "${iface}"; then
            continue
        fi
        if (validate_rfc1918_cidr "${cidr}") >/dev/null 2>&1; then
            local seen=0
            local existing
            for existing in "${found[@]}"; do
                if [[ "${existing}" == "${cidr}" ]]; then
                    seen=1
                    break
                fi
            done
            if (( ! seen )); then
                found+=("${cidr}")
            fi
        fi
    done < <(ip -4 route show proto kernel scope link | awk '{
        cidr=$1; dev="";
        for (i=2; i<=NF; ++i) if ($i=="dev") { dev=$(i+1); break }
        if (cidr ~ /\// && dev != "") print cidr, dev
    }')

    # Fallback to the default-route interface if none matched above.
    if (( ${#found[@]} == 0 )); then
        iface="$(ip -4 route show default | awk '/^default / { for (i=1; i<=NF; ++i) if ($i=="dev") { print $(i+1); exit } }')"
        if [[ -n "${iface}" ]]; then
            cidr="$(ip -4 route show dev "${iface}" proto kernel scope link | awk 'NR==1 { print $1 }')"
            if [[ -n "${cidr}" ]]; then
                found+=("${cidr}")
            fi
        fi
    fi

    (( ${#found[@]} > 0 )) || die "could not detect any LAN/Wi-Fi subnet; pass --subnet explicitly"
    printf '%s\n' "${found[@]}"
}

run_cmd() {
    if (( DRY_RUN )); then
        printf '[dry-run]'
        local arg
        for arg in "$@"; do
            printf ' %s' "${arg}"
        done
        printf '\n'
    else
        "$@"
    fi
}

require_root_and_ufw() {
    if (( DRY_RUN )); then
        return 0
    fi
    command -v ufw >/dev/null 2>&1 || die "'ufw' command not found"
    if (( EUID != 0 )); then
        die "live ufw operation requires root privileges (run via sudo or systemd ExecStartPre=+)"
    fi
}

extract_tagged_rule_numbers_desc() {
    local status_output="$1"
    local tag="$2"
    # Match exact comment token `# <tag>` at end of line or followed by whitespace.
    printf '%s\n' "${status_output}" | awk -v tag="${tag}" '
        /^\[[ ]*[0-9]+\]/ {
            idx = index($0, "# " tag)
            if (idx > 0) {
                after = substr($0, idx + length("# " tag), 1)
                if (after == "" || after == " " || after == "\t") {
                    line = $0
                    sub(/^\[[ ]*/, "", line)
                    sub(/\].*$/, "", line)
                    print line + 0
                }
            }
        }
    ' | sort -rn
}

cmd_up() {
    validate_port "http-port" "${HTTP_PORT}"
    validate_port "https-port" "${HTTPS_PORT}"
    (( HTTP_PORT != HTTPS_PORT )) || die "http-port and https-port must differ (${HTTP_PORT})"
    validate_udp_range "${UDP_RANGE}"
    validate_comment "${COMMENT}"

    if (( ${#SUBNETS[@]} == 0 )); then
        local detected_line
        while IFS= read -r detected_line; do
            [[ -n "${detected_line}" ]] || continue
            SUBNETS+=("${detected_line}")
        done < <(detect_lan_subnets)
    fi

    local subnet
    for subnet in "${SUBNETS[@]}"; do
        validate_rfc1918_cidr "${subnet}"
    done
    require_root_and_ufw

    for subnet in "${SUBNETS[@]}"; do
        run_cmd ufw allow in proto tcp from "${subnet}" to any port "${HTTP_PORT}" comment "${COMMENT}"
        run_cmd ufw allow in proto tcp from "${subnet}" to any port "${HTTPS_PORT}" comment "${COMMENT}"
        run_cmd ufw allow in proto udp from "${subnet}" to any port "${UDP_BEGIN}:${UDP_END}" comment "${COMMENT}"
    done
    if (( ! DRY_RUN )); then
        echo "ghostdmi-firewall: opened TCP ${HTTP_PORT},${HTTPS_PORT} and UDP ${UDP_BEGIN}:${UDP_END} for: ${SUBNETS[*]}"
    fi
}

cmd_down() {
    validate_comment "${COMMENT}"
    require_root_and_ufw

    if (( DRY_RUN )); then
        if [[ -n "${GHOSTDMI_MOCK_UFW_STATUS:-}" ]]; then
            local nums
            nums="$(extract_tagged_rule_numbers_desc "${GHOSTDMI_MOCK_UFW_STATUS}" "${COMMENT}")"
            if [[ -z "${nums}" ]]; then
                echo "[dry-run] no rules tagged '${COMMENT}' to delete"
                return 0
            fi
            local n
            while IFS= read -r n; do
                [[ -n "${n}" ]] || continue
                run_cmd ufw --force delete "${n}"
            done <<< "${nums}"
        else
            echo "[dry-run] ufw status numbered | select exact comment '# ${COMMENT}' | delete in descending order"
            echo "[dry-run] ufw --force delete <rule_num>"
        fi
        return 0
    fi

    local status_output
    status_output="$(ufw status numbered)"
    local nums
    nums="$(extract_tagged_rule_numbers_desc "${status_output}" "${COMMENT}")"
    if [[ -z "${nums}" ]]; then
        return 0
    fi

    local n
    while IFS= read -r n; do
        [[ -n "${n}" ]] || continue
        ufw --force delete "${n}"
    done <<< "${nums}"
}

cmd_status() {
    validate_comment "${COMMENT}"
    require_root_and_ufw

    if (( DRY_RUN )); then
        echo "[dry-run] ufw status numbered (filter comment '# ${COMMENT}')"
        return 0
    fi

    ufw status numbered | awk -v tag="${COMMENT}" '
        /^\[[ ]*[0-9]+\]/ {
            idx = index($0, "# " tag)
            if (idx > 0) {
                after = substr($0, idx + length("# " tag), 1)
                if (after == "" || after == " " || after == "\t") {
                    print
                }
            }
        }
    '
}

if [[ $# -eq 0 ]]; then
    usage >&2
    exit 1
fi

ACTION="$1"
shift

while [[ $# -gt 0 ]]; do
    case "$1" in
        --subnet)
            [[ $# -ge 2 ]] || die "--subnet requires a value"
            SUBNETS+=("$2")
            shift 2
            ;;
        --http-port)
            [[ $# -ge 2 ]] || die "--http-port requires a value"
            HTTP_PORT="$2"
            shift 2
            ;;
        --https-port)
            [[ $# -ge 2 ]] || die "--https-port requires a value"
            HTTPS_PORT="$2"
            shift 2
            ;;
        --udp-range)
            [[ $# -ge 2 ]] || die "--udp-range requires a value"
            UDP_RANGE="$2"
            shift 2
            ;;
        --comment)
            [[ $# -ge 2 ]] || die "--comment requires a value"
            COMMENT="$2"
            shift 2
            ;;
        --allow-non-rfc1918)
            ALLOW_NON_RFC1918=1
            shift
            ;;
        --dry-run)
            DRY_RUN=1
            shift
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            die "unknown option '$1'"
            ;;
    esac
done

case "${ACTION}" in
    up)     cmd_up ;;
    down)   cmd_down ;;
    status) cmd_status ;;
    -h|--help) usage ;;
    *)      die "unknown action '${ACTION}' (expected up, down, or status)" ;;
esac
