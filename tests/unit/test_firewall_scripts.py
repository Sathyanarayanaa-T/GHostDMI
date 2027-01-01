#!/usr/bin/env python3
"""Unit verification for scripts/linux/ghostdmi-firewall.sh and run-with-firewall.sh.

Runs purely with `bash -n` and `--dry-run` (no root, no ufw modification, no network).
"""

import argparse
import os
import shutil
import socket
import subprocess
import sys
from pathlib import Path
from typing import Dict, List, Optional


def run(cmd: List[str], env: Optional[Dict[str, str]] = None) -> subprocess.CompletedProcess:
    full_env = os.environ.copy()
    if env:
        full_env.update(env)
    return subprocess.run(cmd, text=True, capture_output=True, env=full_env, timeout=10)


def assert_eq(actual, expected, msg: str) -> None:
    if actual != expected:
        raise AssertionError(f"{msg}: expected {expected!r}, got {actual!r}")


def assert_true(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--scripts-dir", required=True, help="Path to scripts/linux")
    args = parser.parse_args()

    bash = shutil.which("bash")
    if not bash:
        print("[firewall-test] SKIP: bash not found", flush=True)
        return 77

    scripts_dir = Path(args.scripts_dir)
    fw = str(scripts_dir / "ghostdmi-firewall.sh")
    wrapper = str(scripts_dir / "run-with-firewall.sh")

    # 1. Syntax checks.
    for path in (fw, wrapper):
        res = run([bash, "-n", path])
        assert_eq(res.returncode, 0, f"bash -n failed for {path}: {res.stderr}")

    # 2. Multi-subnet RFC1918 dry-run emits 3 rules per subnet tagged GHOSTDMI-MANAGED.
    res = run([
        bash, fw, "up",
        "--subnet", "192.168.1.0/24",
        "--subnet", "10.20.30.0/24",
        "--http-port", "8080",
        "--https-port", "8443",
        "--udp-range", "50000:50031",
        "--dry-run",
    ])
    assert_eq(res.returncode, 0, f"multi-subnet up failed: {res.stderr}")
    lines = [ln for ln in res.stdout.splitlines() if ln.startswith("[dry-run] ufw allow")]
    assert_eq(len(lines), 6, f"expected 6 ufw allow lines, got: {lines}")
    assert_true(all("GHOSTDMI-MANAGED" in ln for ln in lines), "all rules must carry GHOSTDMI-MANAGED tag")
    assert_true(any("192.168.1.0/24" in ln and "8080" in ln for ln in lines), "missing 192.168.1.0/24 HTTP rule")
    assert_true(any("10.20.30.0/24" in ln and "50000:50031" in ln for ln in lines), "missing 10.20.30.0/24 UDP rule")

    # 3. Non-RFC1918 rejected by default, allowed with --allow-non-rfc1918 for /16../32.
    res = run([bash, fw, "up", "--subnet", "172.15.0.0/16", "--dry-run"])
    assert_true(res.returncode != 0, "non-RFC1918 subnet must be rejected without opt-in")

    res = run([bash, fw, "up", "--subnet", "172.15.0.0/16", "--allow-non-rfc1918", "--dry-run"])
    assert_eq(res.returncode, 0, f"non-RFC1918 /16 with opt-in should succeed: {res.stderr}")

    # 4. Overly broad /8 non-RFC1918 and wildcards must ALWAYS be rejected.
    for bad_cidr in ("172.0.0.0/8", "100.0.0.0/8", "0.0.0.0/0", "::/0", "any", "192.168.1.5/24"):
        res = run([bash, fw, "up", "--subnet", bad_cidr, "--allow-non-rfc1918", "--dry-run"])
        assert_true(res.returncode != 0, f"subnet '{bad_cidr}' must be rejected even with --allow-non-rfc1918")

    # 5. Identical HTTP/HTTPS ports rejected.
    res = run([bash, fw, "up", "--subnet", "192.168.1.0/24", "--http-port", "8080", "--https-port", "8080", "--dry-run"])
    assert_true(res.returncode != 0, "identical http/https ports must be rejected")

    # 6. `down --dry-run` deletes ONLY exact `# GHOSTDMI-MANAGED` tags in descending order.
    mock_status = "\n".join([
        "Status: active",
        "[ 1] 22/tcp ALLOW IN Anywhere # SSH",
        "[ 2] 8080/tcp ALLOW IN 192.168.1.0/24 # GHOSTDMI-MANAGED",
        "[ 3] 9999/tcp ALLOW IN Anywhere # GHOSTDMI-MANAGED2",
        "[ 4] 8443/tcp ALLOW IN 192.168.1.0/24 # GHOSTDMI-MANAGED",
        "[10] 50000:50031/udp ALLOW IN 192.168.1.0/24 # GHOSTDMI-MANAGED",
    ])
    res = run([bash, fw, "down", "--dry-run"], env={"GHOSTDMI_MOCK_UFW_STATUS": mock_status})
    assert_eq(res.returncode, 0, f"down dry-run failed: {res.stderr}")
    del_lines = [ln.strip() for ln in res.stdout.splitlines() if "delete" in ln]
    assert_eq(
        del_lines,
        [
            "[dry-run] ufw --force delete 10",
            "[dry-run] ufw --force delete 4",
            "[dry-run] ufw --force delete 2",
        ],
        f"unexpected rule deletion order/selection: {del_lines}",
    )

    # 7. run-with-firewall.sh syncs daemon ports, forwards --allow-non-lan, and cleans up.
    res = run([
        bash, wrapper,
        "--dry-run",
        "--subnet", "172.15.0.0/16",
        "--",
        "/bin/true",
        "--http-port", "18080",
        "--https-port", "18443",
        "--rtc-port-begin", "51000",
        "--rtc-port-end", "51015",
        "--allow-non-lan",
    ])
    assert_eq(res.returncode, 0, f"wrapper dry-run failed: {res.stderr}")
    assert_true("port 18080" in res.stdout, f"missing synced HTTP port 18080: {res.stdout}")
    assert_true("port 18443" in res.stdout, f"missing synced HTTPS port 18443: {res.stdout}")
    assert_true("port 51000:51015" in res.stdout, f"missing synced UDP range: {res.stdout}")
    assert_true("[dry-run] exec /bin/true" in res.stdout, f"missing exec line: {res.stdout}")
    assert_true("select exact comment '# GHOSTDMI-MANAGED'" in res.stdout, f"missing cleanup down: {res.stdout}")

    # 8. Busy-port fallback keeps ufw and daemon args synchronized.
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as busy_sock:
        busy_sock.bind(("0.0.0.0", 0))
        busy_sock.listen(1)
        busy_port = busy_sock.getsockname()[1]
        res = run([
            bash, wrapper,
            "--dry-run",
            "--subnet", "192.168.1.0/24",
            "--",
            "/bin/true",
            "--http-port", str(busy_port),
            "--https-port", "18444",
        ])
        assert_eq(res.returncode, 0, f"wrapper busy-port dry-run failed: {res.stderr}")
        assert_true(f"HTTP port {busy_port} is busy; using port " in res.stdout,
                    f"expected busy-port fallback message, got: {res.stdout}")
        # Extract fallback port and verify it matches exec line.
        marker = f"HTTP port {busy_port} is busy; using port "
        fallback_port = res.stdout.split(marker, 1)[1].splitlines()[0].strip()
        assert_true(f"port {fallback_port} comment GHOSTDMI-MANAGED" in res.stdout,
                    f"ufw did not receive fallback port {fallback_port}: {res.stdout}")
        assert_true(f"--http-port {fallback_port}" in res.stdout,
                    f"daemon exec did not receive fallback port {fallback_port}: {res.stdout}")

    print("[firewall-test] PASS: all 8 firewall script safety assertions passed", flush=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
