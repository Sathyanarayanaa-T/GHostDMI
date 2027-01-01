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
    parser.add_argument("--screenshot-dir", default=None, help="Optional dir for multi-view inspection shots")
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

                # Hidden banners / toast / dirty save bar must stay hidden on load.
                assert not page.locator("#errorBanner").is_visible(), "errorBanner must be hidden on load"
                assert not page.locator("#toast").is_visible(), "toast must be hidden on load"
                assert not page.locator("#saveBar").is_visible(), "saveBar must be hidden on load"

                # Logo image must load cleanly (naturalWidth > 0).
                logo_loaded = page.evaluate(
                    "() => { const img = document.querySelector('.brand-icon'); return img && img.complete && img.naturalWidth > 0; }"
                )
                assert logo_loaded, "GHostDMI logo PNG failed to load in Host Control UI"

                # Verify primary CTA touch target height >= 44px.
                btn_box = page.locator("#primaryToggleBtn").bounding_box()
                assert btn_box and btn_box["height"] >= 44 and btn_box["width"] >= 44, btn_box

                if args.screenshot_dir:
                    page.screenshot(path=f"{args.screenshot_dir}/overview-light.png", full_page=True)

                # Navigate to Display & Quality and verify conditional inputs + dirty bar.
                page.click("#tab-display")
                assert page.locator("#view-display").is_visible()
                assert not page.locator("#customDimsRow").is_visible(), "customDimsRow must be hidden for 1080p preset"
                assert not page.locator("#customFpsRow").is_visible(), "customFpsRow must be hidden for 60 FPS preset"

                # Selecting Custom resolution reveals Width/Height inputs and triggers dirty save bar.
                page.select_option("#resPreset", "custom")
                assert page.locator("#customDimsRow").is_visible(), "customDimsRow must appear for Custom preset"
                page.fill("#width", "1921")
                assert page.locator("#saveBar").is_visible(), "saveBar must appear when form is dirty"
                page.click("#saveDraftBtn")
                assert "even width" in (page.locator("#widthError").text_content() or "").lower()

                # Discard reverts cleanly and hides saveBar.
                page.click("#discardDraftBtn")
                assert not page.locator("#saveBar").is_visible(), "saveBar must hide after Discard"
                assert not page.locator("#customDimsRow").is_visible(), "customDimsRow must hide again after Discard"

                # Verify Custom FPS conditional row + Audio Device conditional row.
                page.locator("label.segment-option", has=page.locator("#fpsCustom")).click()
                assert page.locator("#customFpsRow").is_visible(), "customFpsRow must appear for Custom FPS"
                page.locator("label.segment-option", has=page.locator("#fps60")).click()
                assert not page.locator("#customFpsRow").is_visible(), "customFpsRow must hide for 60 FPS"
                assert page.locator("#audioTargetRow").is_visible()
                page.locator("label.switch", has=page.locator("#audioEnabled")).click()
                assert not page.locator("#audioTargetRow").is_visible()
                page.locator("label.switch", has=page.locator("#audioEnabled")).click()

                # Switch to Test Pattern (Synthetic) and capture Display & Quality view.
                page.locator("label.segment-option", has=page.locator("#sourceSynthetic")).click()
                assert page.locator("#saveBar").is_visible(), "saveBar must appear after switching source"
                if args.screenshot_dir:
                    page.wait_for_timeout(200)
                    page.screenshot(path=f"{args.screenshot_dir}/display-dirty.png", full_page=True)

                # Network & Access view + conditional pairing token row.
                page.click("#tab-network")
                assert page.locator("#view-network").is_visible()
                assert page.locator("#authTokenRow").is_visible()
                page.locator("label.switch", has=page.locator("#requireAuth")).click()
                assert not page.locator("#authTokenRow").is_visible()
                assert page.locator("#noAuthWarning").is_visible()
                page.locator("label.switch", has=page.locator("#requireAuth")).click()
                if args.screenshot_dir:
                    page.screenshot(path=f"{args.screenshot_dir}/network.png", full_page=True)

                # Advanced view + Reset confirmation.
                page.click("#tab-advanced")
                assert page.locator("#view-advanced").is_visible()
                if args.screenshot_dir:
                    page.screenshot(path=f"{args.screenshot_dir}/advanced.png", full_page=True)

                # Dark mode toggle check.
                page.click("#themeToggleBtn")
                assert page.evaluate("() => document.documentElement.getAttribute('data-theme')") == "dark"
                page.click("#tab-overview")
                if args.screenshot_dir:
                    page.wait_for_timeout(220)
                    page.screenshot(path=f"{args.screenshot_dir}/overview-dark.png", full_page=True)
                page.click("#themeToggleBtn")

                # Start Streaming via Alt+S shortcut!
                page.keyboard.press("Alt+s")
                page.wait_for_function(
                    "() => document.getElementById('statusText')?.textContent === 'Waiting for Viewer'",
                    timeout=8000,
                )
                assert not page.locator("#saveBar").is_visible(), "saveBar must clear once Start applies config"
                assert page.locator("#viewerLinksPanel").is_visible(), "viewer links must appear when ready"
                assert page.locator("#pairingTokenRow").is_visible(), "pairing token row must appear when auth enabled"
                tok = (page.locator("#activePairingToken").text_content() or "").strip()
                assert len(tok) == 12, f"expected 12-char pairing token, got {tok!r}"

                if args.screenshot:
                    page.screenshot(path=args.screenshot, full_page=True)

                # Help dialog check.
                page.click("#helpBtn")
                assert page.locator("#helpDialog").is_visible()
                page.click("#helpCloseBtn")
                assert not page.locator("#helpDialog").is_visible()

                # Narrow viewport (640px reflow — zero horizontal overflow).
                page.set_viewport_size({"width": 640, "height": 900})
                overflow = page.evaluate(
                    "() => document.documentElement.scrollWidth > window.innerWidth + 1"
                )
                assert not overflow, "Horizontal overflow detected at 640px width"
                if args.mobile_screenshot:
                    page.screenshot(path=args.mobile_screenshot, full_page=True)

                # Confirmation dialog Cancel/Confirm check.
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
                print(
                    "[control-ui-e2e] PASS: 4-view nav, logo, dirty bar, conditional fields, "
                    "theme toggle, Alt+S start/stop, validation, 44px targets, 640px reflow, 0 errors",
                    flush=True,
                )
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
