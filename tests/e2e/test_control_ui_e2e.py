#!/usr/bin/env python3
"""Playwright E2E test for the loopback Host Control UI (`ghostdmi --ui`)."""

import argparse
import re
import signal
import subprocess
import sys
import time


def wait_for_ui_url(proc: subprocess.Popen, timeout_s: float = 10.0) -> str:
    deadline = time.monotonic() + timeout_s
    buf = ""
    while time.monotonic() < deadline:
        line = proc.stdout.readline() if proc.stdout else ""
        if line:
            buf += line
            m = re.search(r"http://127\.0\.0\.1:(\d+)/", line)
            if m:
                return m.group(0)
        elif proc.poll() is not None:
            raise RuntimeError(f"Daemon exited early ({proc.returncode}): {buf}")
        else:
            time.sleep(0.05)
    raise RuntimeError(f"Timed out waiting for Host Control UI URL. Output: {buf}")


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", required=True)
    parser.add_argument("--web-dir", required=True)
    parser.add_argument("--screenshot", default=None, help="Optional desktop screenshot output path")
    parser.add_argument("--mobile-screenshot", default=None, help="Optional narrow/200%% zoom screenshot path")
    args = parser.parse_args()

    try:
        from playwright.sync_api import sync_playwright
    except ImportError:
        print("[control-ui-e2e] SKIP: playwright not installed", flush=True)
        return 77

    proc = subprocess.Popen(
        [
            args.binary,
            "--ui",
            "--no-open-browser",
            "--ui-port", "0",
            "--web-dir", args.web_dir,
            "--bind", "127.0.0.1",
            "--http-port", "0",
            "--https-port", "0",
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )

    console_errors = []
    page_errors = []
    try:
        ui_url = wait_for_ui_url(proc)

        with sync_playwright() as p:
            browser = p.chromium.launch(headless=True, args=["--no-sandbox"])
            try:
                page = browser.new_page(viewport={"width": 1280, "height": 900})
                page.on("console", lambda m: console_errors.append(m.text) if m.type == "error" else None)
                page.on("pageerror", lambda e: page_errors.append(str(e)))

                page.goto(ui_url, wait_until="domcontentloaded", timeout=10000)
                page.wait_for_function(
                    "() => document.getElementById('statusText')?.textContent === 'Stopped'",
                    timeout=5000,
                )

                # Hidden error banner / toast must stay hidden (regression check for CSS [hidden] rule).
                assert not page.locator("#errorBanner").is_visible(), "errorBanner must be hidden on load"
                assert not page.locator("#toast").is_visible(), "toast must be hidden on load"

                # Verify touch target sizes >= 44px on primary controls (exceeds WCAG 2.5.8).
                btn_box = page.locator("#primaryToggleBtn").bounding_box()
                assert btn_box and btn_box["height"] >= 44 and btn_box["width"] >= 44, btn_box

                # Verify inline validation catches odd video width before hitting server.
                page.fill("#width", "1921")
                page.click("#saveDraftBtn")
                assert "even width" in (page.locator("#widthError").text_content() or "").lower()
                page.fill("#width", "1920")

                # Switch to Synthetic Test Pattern and Start Streaming!
                page.check("#sourceSynthetic")
                page.click("#primaryToggleBtn")
                page.wait_for_function(
                    "() => document.getElementById('statusText')?.textContent === 'Waiting for Viewer'",
                    timeout=8000,
                )
                assert page.locator("#viewerLinksPanel").is_visible(), "viewer links must appear when ready"
                assert page.locator("#pairingTokenRow").is_visible(), "pairing token row must appear when auth enabled"
                tok = (page.locator("#activePairingToken").text_content() or "").strip()
                assert len(tok) == 12, f"expected 12-char pairing token, got {tok!r}"

                if args.screenshot:
                    page.screenshot(path=args.screenshot, full_page=True)

                # Narrow viewport (simulating 200% zoom reflow — zero horizontal overflow).
                page.set_viewport_size({"width": 640, "height": 900})
                overflow = page.evaluate(
                    "() => document.documentElement.scrollWidth > window.innerWidth + 1"
                )
                assert not overflow, "Horizontal overflow detected at 640px width (200% zoom check)"
                if args.mobile_screenshot:
                    page.screenshot(path=args.mobile_screenshot, full_page=True)

                # Regression check: confirmation dialog Cancel/Confirm buttons must close cleanly.
                page.evaluate("() => document.getElementById('confirmDialog').showModal()")
                assert page.locator("#confirmDialog").is_visible(), "confirmDialog must open"
                page.click("#confirmCancelBtn")
                assert not page.locator("#confirmDialog").is_visible(), "confirmCancelBtn must close dialog"
                page.evaluate("() => document.getElementById('confirmDialog').showModal()")
                page.click("#confirmProceedBtn")
                assert not page.locator("#confirmDialog").is_visible(), "confirmProceedBtn must close dialog"

                # Stop Streaming and confirm clean return to Stopped.
                page.set_viewport_size({"width": 1280, "height": 900})
                page.click("#primaryToggleBtn")
                page.wait_for_function(
                    "() => document.getElementById('statusText')?.textContent === 'Stopped'",
                    timeout=8000,
                )

                assert not console_errors, f"Console errors: {console_errors}"
                assert not page_errors, f"Page errors: {page_errors}"
                print("[control-ui-e2e] PASS: start/stop, inline validation, 44px targets, reflow, 0 errors", flush=True)
            finally:
                browser.close()
    finally:
        proc.send_signal(signal.SIGTERM)
        try:
            proc.wait(timeout=5.0)
        except subprocess.TimeoutExpired:
            proc.kill()
            proc.wait(timeout=5.0)
    return 0


if __name__ == "__main__":
    sys.exit(main())
