(() => {
  "use strict";

  const CSRF_TOKEN =
    document.querySelector('meta[name="ghostdmi-csrf"]')?.getAttribute("content") || "";

  const DEFAULT_CONFIG = {
    synthetic: false,
    enable_http: true,
    enable_tls: true,
    lan_only: true,
    require_auth: true,
    allow_takeover: false,
    auth_token: "",
    force_shm: false,
    no_audio: false,
    bind_address: "0.0.0.0",
    web_dir: "web",
    portal_token_path: "",
    audio_target: "",
    display_id: "",
    http_port: 8080,
    https_port: 8443,
    rtc_port_begin: 50000,
    rtc_port_end: 50031,
    profile: "auto",
    encoder: "auto",
    width: 1920,
    height: 1080,
    fps: 60,
    bitrate_kbps: 18000,
    duration_sec: 0,
    manage_firewall: false,
  };

  const els = {
    statusBadge: document.getElementById("statusBadge"),
    statusGlyph: document.getElementById("statusGlyph"),
    statusText: document.getElementById("statusText"),
    platformText: document.getElementById("platformText"),
    stateDescription: document.getElementById("stateDescription"),
    primaryToggleBtn: document.getElementById("primaryToggleBtn"),
    primaryBtnGlyph: document.getElementById("primaryBtnGlyph"),
    primaryBtnText: document.getElementById("primaryBtnText"),
    errorBanner: document.getElementById("errorBanner"),
    errorTitle: document.getElementById("errorTitle"),
    errorMessage: document.getElementById("errorMessage"),
    dismissErrorBtn: document.getElementById("dismissErrorBtn"),
    viewerLinksPanel: document.getElementById("viewerLinksPanel"),
    pairingTokenRow: document.getElementById("pairingTokenRow"),
    activePairingToken: document.getElementById("activePairingToken"),
    copyPairingTokenBtn: document.getElementById("copyPairingTokenBtn"),
    viewerUrlsList: document.getElementById("viewerUrlsList"),
    keyframeBtn: document.getElementById("keyframeBtn"),
    openMetricsLink: document.getElementById("openMetricsLink"),
    settingsForm: document.getElementById("settingsForm"),
    sourceLive: document.getElementById("sourceLive"),
    sourceSynthetic: document.getElementById("sourceSynthetic"),
    syntheticNote: document.getElementById("syntheticNote"),
    displaySection: document.getElementById("displaySection"),
    displayContent: document.getElementById("displayContent"),
    refreshDisplaysBtn: document.getElementById("refreshDisplaysBtn"),
    audioEnabled: document.getElementById("audioEnabled"),
    audioTarget: document.getElementById("audioTarget"),
    resPreset: document.getElementById("resPreset"),
    width: document.getElementById("width"),
    height: document.getElementById("height"),
    fps: document.getElementById("fps"),
    profile: document.getElementById("profile"),
    encoder: document.getElementById("encoder"),
    bitrateRange: document.getElementById("bitrateRange"),
    bitrateNumber: document.getElementById("bitrateNumber"),
    forceShm: document.getElementById("forceShm"),
    lanOnly: document.getElementById("lanOnly"),
    nonLanWarning: document.getElementById("nonLanWarning"),
    bindAddress: document.getElementById("bindAddress"),
    enableHttp: document.getElementById("enableHttp"),
    httpPort: document.getElementById("httpPort"),
    enableTls: document.getElementById("enableTls"),
    httpsPort: document.getElementById("httpsPort"),
    rtcPortBegin: document.getElementById("rtcPortBegin"),
    rtcPortEnd: document.getElementById("rtcPortEnd"),
    durationSec: document.getElementById("durationSec"),
    webDir: document.getElementById("webDir"),
    portalTokenPath: document.getElementById("portalTokenPath"),
    portalTokenPathField: document.getElementById("portalTokenPathField"),
    requireAuth: document.getElementById("requireAuth"),
    noAuthWarning: document.getElementById("noAuthWarning"),
    authToken: document.getElementById("authToken"),
    allowTakeover: document.getElementById("allowTakeover"),
    manageFirewall: document.getElementById("manageFirewall"),
    firewallBadge: document.getElementById("firewallBadge"),
    firewallGlyph: document.getElementById("firewallGlyph"),
    firewallStatusText: document.getElementById("firewallStatusText"),
    firewallSubnets: document.getElementById("firewallSubnets"),
    firewallNonLanCallout: document.getElementById("firewallNonLanCallout"),
    firewallNonLanText: document.getElementById("firewallNonLanText"),
    firewallErrorCallout: document.getElementById("firewallErrorCallout"),
    firewallErrorText: document.getElementById("firewallErrorText"),
    firewallLinuxControls: document.getElementById("firewallLinuxControls"),
    openFirewallBtn: document.getElementById("openFirewallBtn"),
    closeFirewallBtn: document.getElementById("closeFirewallBtn"),
    refreshFirewallBtn: document.getElementById("refreshFirewallBtn"),
    firewallManualBox: document.getElementById("firewallManualBox"),
    firewallManualCmd: document.getElementById("firewallManualCmd"),
    copyFirewallCmdBtn: document.getElementById("copyFirewallCmdBtn"),
    saveDraftBtn: document.getElementById("saveDraftBtn"),
    resetDefaultsBtn: document.getElementById("resetDefaultsBtn"),
    unsavedIndicator: document.getElementById("unsavedIndicator"),
    activeEncoderChip: document.getElementById("activeEncoderChip"),
    activeEncoderText: document.getElementById("activeEncoderText"),
    kpiCapture: document.getElementById("kpiCapture"),
    kpiEncode: document.getElementById("kpiEncode"),
    kpiPacketize: document.getElementById("kpiPacketize"),
    kpiBitrate: document.getElementById("kpiBitrate"),
    kpiProfile: document.getElementById("kpiProfile"),
    kpiZeroCopy: document.getElementById("kpiZeroCopy"),
    kpiFrames: document.getElementById("kpiFrames"),
    kpiDrops: document.getElementById("kpiDrops"),
    kpiRtt: document.getElementById("kpiRtt"),
    toast: document.getElementById("toast"),
    toastMessage: document.getElementById("toastMessage"),
    toastUndoBtn: document.getElementById("toastUndoBtn"),
    toastCloseBtn: document.getElementById("toastCloseBtn"),
    confirmDialog: document.getElementById("confirmDialog"),
    confirmTitle: document.getElementById("confirmTitle"),
    confirmDesc: document.getElementById("confirmDesc"),
    confirmCancelBtn: document.getElementById("confirmCancelBtn"),
    confirmProceedBtn: document.getElementById("confirmProceedBtn"),
  };

  let lastStatus = null;
  let lastDisplays = null;
  let formHydrated = false;
  let dirty = false;
  let selectedDisplayId = "";
  let toastTimer = null;
  let undoCallback = null;
  let pollTimer = null;

  function showError(title, message) {
    els.errorTitle.textContent = title;
    els.errorMessage.textContent = message;
    els.errorBanner.hidden = false;
  }

  function clearError() {
    els.errorBanner.hidden = true;
    els.errorMessage.textContent = "";
  }

  function showToast(message, onUndo = null) {
    if (toastTimer) {
      clearTimeout(toastTimer);
    }
    els.toastMessage.textContent = message;
    undoCallback = onUndo;
    els.toastUndoBtn.hidden = !onUndo;
    els.toast.hidden = false;
    toastTimer = setTimeout(() => {
      els.toast.hidden = true;
      undoCallback = null;
    }, onUndo ? 7000 : 3500);
  }

  function confirmAction(title, description, proceedLabel) {
    return new Promise((resolve) => {
      els.confirmTitle.textContent = title;
      els.confirmDesc.textContent = description;
      els.confirmProceedBtn.textContent = proceedLabel || "Confirm";
      const onClose = () => {
        els.confirmDialog.removeEventListener("close", onClose);
        resolve(els.confirmDialog.returnValue === "confirm");
      };
      els.confirmDialog.addEventListener("close", onClose);
      els.confirmDialog.returnValue = "cancel";
      els.confirmDialog.showModal();
      els.confirmCancelBtn.focus();
    });
  }

  els.confirmCancelBtn.addEventListener("click", () => {
    els.confirmDialog.close("cancel");
  });
  els.confirmProceedBtn.addEventListener("click", () => {
    els.confirmDialog.close("confirm");
  });
  els.confirmDialog.addEventListener("click", (ev) => {
    if (ev.target === els.confirmDialog) {
      els.confirmDialog.close("cancel");
    }
  });

  async function apiGet(url) {
    const resp = await fetch(url, { cache: "no-store" });
    if (!resp.ok) {
      throw new Error(`Request to ${url} failed (HTTP ${resp.status}).`);
    }
    return resp.json();
  }

  async function apiPost(url, payload) {
    const resp = await fetch(url, {
      method: "POST",
      headers: {
        "Content-Type": "application/json",
        "X-GHostDMI-Token": CSRF_TOKEN,
      },
      body: JSON.stringify(payload || {}),
      cache: "no-store",
    });
    let data = {};
    try {
      data = await resp.json();
    } catch {
      data = { ok: false, message: `Server returned HTTP ${resp.status}.` };
    }
    return { status: resp.status, data };
  }

  function setFieldError(id, msg) {
    const errEl = document.getElementById(`${id}Error`);
    const inputEl = document.getElementById(id);
    if (errEl) {
      errEl.textContent = msg || "";
    }
    if (inputEl) {
      if (msg) {
        inputEl.setAttribute("aria-invalid", "true");
      } else {
        inputEl.removeAttribute("aria-invalid");
      }
    }
  }

  function clearFieldErrors() {
    for (const id of [
      "width",
      "height",
      "fps",
      "bitrateNumber",
      "bindAddress",
      "httpPort",
      "httpsPort",
      "rtcPortBegin",
      "rtcPortEnd",
      "durationSec",
      "authToken",
    ]) {
      setFieldError(id, "");
    }
  }

  function setDirty(flag) {
    dirty = flag;
    els.unsavedIndicator.textContent = flag ? "Unsaved changes — will apply when you start or click Apply." : "";
  }

  function syncPresetFromDimensions() {
    const key = `${els.width.value}x${els.height.value}`;
    if (key === "1920x1080" || key === "1280x720" || key === "2560x1440") {
      els.resPreset.value = key;
    } else {
      els.resPreset.value = "custom";
    }
  }

  function applyConfigToForm(cfg) {
    els.sourceSynthetic.checked = Boolean(cfg.synthetic);
    els.sourceLive.checked = !cfg.synthetic;
    selectedDisplayId = cfg.display_id || "";
    els.audioEnabled.checked = !cfg.no_audio;
    els.audioTarget.value = cfg.audio_target || "";
    els.width.value = cfg.width ?? 1920;
    els.height.value = cfg.height ?? 1080;
    syncPresetFromDimensions();
    els.fps.value = cfg.fps ?? 60;
    els.profile.value = cfg.profile || "auto";
    els.encoder.value = cfg.encoder || "auto";
    const br = cfg.bitrate_kbps ?? 18000;
    els.bitrateNumber.value = br;
    els.bitrateRange.value = Math.min(50000, Math.max(500, br));
    els.forceShm.checked = Boolean(cfg.force_shm);
    els.lanOnly.checked = cfg.lan_only !== false;
    els.nonLanWarning.hidden = els.lanOnly.checked;
    if (els.requireAuth) {
      els.requireAuth.checked = cfg.require_auth !== false;
      els.noAuthWarning.hidden = els.requireAuth.checked;
      els.authToken.disabled = !els.requireAuth.checked;
    }
    if (els.authToken) {
      els.authToken.value = cfg.auth_token || "";
    }
    if (els.allowTakeover) {
      els.allowTakeover.checked = Boolean(cfg.allow_takeover);
    }
    els.bindAddress.value = cfg.bind_address || "0.0.0.0";
    els.enableHttp.checked = cfg.enable_http !== false;
    els.httpPort.value = cfg.http_port ?? 8080;
    els.httpPort.disabled = !els.enableHttp.checked;
    els.enableTls.checked = cfg.enable_tls !== false;
    els.httpsPort.value = cfg.https_port ?? 8443;
    els.httpsPort.disabled = !els.enableTls.checked;
    els.rtcPortBegin.value = cfg.rtc_port_begin ?? 50000;
    els.rtcPortEnd.value = cfg.rtc_port_end ?? 50031;
    els.durationSec.value = cfg.duration_sec ?? 0;
    els.webDir.value = cfg.web_dir || "web";
    els.portalTokenPath.value = cfg.portal_token_path || "";
    if (els.manageFirewall) {
      els.manageFirewall.checked = Boolean(cfg.manage_firewall);
    }
    updateSourceVisibility();
  }

  function readConfigFromForm() {
    return {
      synthetic: els.sourceSynthetic.checked,
      enable_http: els.enableHttp.checked,
      enable_tls: els.enableTls.checked,
      lan_only: els.lanOnly.checked,
      require_auth: els.requireAuth ? els.requireAuth.checked : true,
      allow_takeover: Boolean(els.allowTakeover?.checked),
      auth_token: els.authToken ? els.authToken.value.trim() : "",
      force_shm: els.forceShm.checked,
      no_audio: !els.audioEnabled.checked,
      bind_address: els.bindAddress.value.trim() || "0.0.0.0",
      web_dir: els.webDir.value.trim() || "web",
      portal_token_path: els.portalTokenPath.value.trim(),
      audio_target: els.audioTarget.value.trim(),
      display_id: selectedDisplayId,
      http_port: parseInt(els.httpPort.value, 10),
      https_port: parseInt(els.httpsPort.value, 10),
      rtc_port_begin: parseInt(els.rtcPortBegin.value, 10),
      rtc_port_end: parseInt(els.rtcPortEnd.value, 10),
      profile: els.profile.value,
      encoder: els.encoder.value,
      width: parseInt(els.width.value, 10),
      height: parseInt(els.height.value, 10),
      fps: parseInt(els.fps.value, 10),
      bitrate_kbps: parseInt(els.bitrateNumber.value, 10),
      duration_sec: parseInt(els.durationSec.value, 10) || 0,
      manage_firewall: Boolean(els.manageFirewall?.checked),
    };
  }

  function isValidIpv4(ip) {
    const parts = ip.split(".");
    if (parts.length !== 4) return false;
    return parts.every((p) => /^\d{1,3}$/.test(p) && Number(p) >= 0 && Number(p) <= 255);
  }

  function validateForm(cfg) {
    clearFieldErrors();
    let firstInvalid = null;
    const err = (id, msg) => {
      setFieldError(id, msg);
      if (!firstInvalid) firstInvalid = document.getElementById(id);
    };

    if (!Number.isInteger(cfg.width) || cfg.width < 16 || cfg.width > 7680 || cfg.width % 2 !== 0) {
      err("width", "Enter an even width between 16 and 7680.");
    }
    if (!Number.isInteger(cfg.height) || cfg.height < 16 || cfg.height > 4320 || cfg.height % 2 !== 0) {
      err("height", "Enter an even height between 16 and 4320.");
    }
    if (!Number.isInteger(cfg.fps) || cfg.fps < 1 || cfg.fps > 240) {
      err("fps", "Enter a frame rate between 1 and 240.");
    }
    if (!Number.isInteger(cfg.bitrate_kbps) || cfg.bitrate_kbps < 500 || cfg.bitrate_kbps > 100000) {
      err("bitrateNumber", "Enter a bitrate between 500 and 100000 kbps.");
    }
    if (!cfg.enable_http && !cfg.enable_tls) {
      err("httpPort", "Enable at least HTTP or HTTPS so viewers can connect.");
      els.advancedDrawer.open = true;
    }
    if (cfg.enable_http && (!Number.isInteger(cfg.http_port) || cfg.http_port < 0 || cfg.http_port > 65535)) {
      err("httpPort", "HTTP port must be 0–65535.");
      els.advancedDrawer.open = true;
    }
    if (cfg.enable_tls && (!Number.isInteger(cfg.https_port) || cfg.https_port < 0 || cfg.https_port > 65535)) {
      err("httpsPort", "HTTPS port must be 0–65535.");
      els.advancedDrawer.open = true;
    }
    if (cfg.enable_http && cfg.enable_tls && cfg.http_port !== 0 && cfg.http_port === cfg.https_port) {
      err("httpsPort", "HTTPS port must differ from HTTP port.");
      els.advancedDrawer.open = true;
    }
    if (!Number.isInteger(cfg.rtc_port_begin) || cfg.rtc_port_begin < 1 || cfg.rtc_port_begin > 65535) {
      err("rtcPortBegin", "UDP start port must be 1–65535.");
      els.advancedDrawer.open = true;
    }
    if (!Number.isInteger(cfg.rtc_port_end) || cfg.rtc_port_end < 1 || cfg.rtc_port_end > 65535) {
      err("rtcPortEnd", "UDP end port must be 1–65535.");
      els.advancedDrawer.open = true;
    }
    if (cfg.rtc_port_begin > cfg.rtc_port_end) {
      err("rtcPortEnd", "End port must be >= start port.");
      els.advancedDrawer.open = true;
    }
    if (!isValidIpv4(cfg.bind_address)) {
      err("bindAddress", "Enter a valid IPv4 address such as 0.0.0.0 or 127.0.0.1.");
      els.advancedDrawer.open = true;
    }
    if (cfg.duration_sec < 0 || cfg.duration_sec > 86400) {
      err("durationSec", "Auto-stop must be 0–86400 seconds.");
      els.advancedDrawer.open = true;
    }
    if (cfg.auth_token && (/[\s?&#]/.test(cfg.auth_token) || cfg.auth_token.length > 128)) {
      err("authToken", "Token must be <= 128 chars with no spaces, ?, &, or #.");
      els.advancedDrawer.open = true;
    }

    if (firstInvalid) {
      firstInvalid.focus();
      return false;
    }
    return true;
  }

  function mapServerErrorField(field) {
    const map = {
      bitrate_kbps: "bitrateNumber",
      bind_address: "bindAddress",
      http_port: "httpPort",
      https_port: "httpsPort",
      rtc_port_begin: "rtcPortBegin",
      rtc_port_end: "rtcPortEnd",
      duration_sec: "durationSec",
      auth_token: "authToken",
      enable_http: "httpPort",
    };
    return map[field] || field;
  }

  function updateSourceVisibility() {
    const isSynth = els.sourceSynthetic.checked;
    els.syntheticNote.hidden = !isSynth;
    if (isSynth) {
      els.displayContent.innerHTML =
        '<div class="inline-callout callout-info">Synthetic Test Pattern generates a 1080p60 color-bar image and 440 Hz tone in memory — no display capture is required.</div>';
    } else if (lastDisplays) {
      renderDisplays(lastDisplays);
    }
  }

  function renderDisplays(data) {
    lastDisplays = data;
    if (els.sourceSynthetic.checked) {
      return;
    }

    const container = els.displayContent;
    container.innerHTML = "";

    if (data.mode === "dxgi") {
      if (!data.displays || data.displays.length === 0) {
        const box = document.createElement("div");
        box.className = "inline-callout callout-warn";
        box.textContent =
          data.note || "No active monitors were detected. Connect a display and click Refresh Displays.";
        container.appendChild(box);
        return;
      }

      const grid = document.createElement("div");
      grid.className = "display-grid";
      grid.setAttribute("role", "radiogroup");
      grid.setAttribute("aria-label", "Choose monitor to stream");

      // Option: Primary / Auto
      const autoCard = buildDisplayCard({
        id: "",
        title: "Primary Monitor (Automatic)",
        meta: "Follows your Windows main display",
        checked: selectedDisplayId === "",
      });
      grid.appendChild(autoCard);

      for (const d of data.displays) {
        const label = d.is_primary ? `${d.id} (Primary)` : d.id;
        const meta = `${d.width} × ${d.height} • position (${d.desktop_left}, ${d.desktop_top})${d.is_attached ? "" : " • detached"}`;
        grid.appendChild(
          buildDisplayCard({
            id: d.id,
            title: label,
            meta,
            checked: selectedDisplayId.toLowerCase() === d.id.toLowerCase(),
          })
        );
      }
      container.appendChild(grid);
      return;
    }

    if (data.mode === "portal") {
      const box = document.createElement("div");
      box.className = data.portal_token_exists
        ? "inline-callout callout-sage"
        : "inline-callout callout-info";

      const p = document.createElement("p");
      p.style.margin = "0 0 0.6rem";
      p.textContent = data.portal_token_exists
        ? "Wayland screen permission is saved. Pressing Start Streaming will reuse your previously selected screen or window automatically."
        : "On Linux Wayland, your desktop opens a secure system picker when you press Start Streaming so you can choose any monitor or window.";
      box.appendChild(p);

      const actionRow = document.createElement("div");
      actionRow.style.display = "flex";
      actionRow.style.flexWrap = "wrap";
      actionRow.style.alignItems = "center";
      actionRow.style.gap = "0.75rem";

      const resetBtn = document.createElement("button");
      resetBtn.type = "button";
      resetBtn.className = "btn btn-secondary";
      resetBtn.textContent = "Choose a Different Screen / Window Next Start";
      resetBtn.disabled = !data.portal_token_exists;
      resetBtn.addEventListener("click", handleResetPortalToken);
      actionRow.appendChild(resetBtn);

      if (data.portal_token_path) {
        const pathSpan = document.createElement("span");
        pathSpan.className = "field-help";
        pathSpan.textContent = `Token file: ${data.portal_token_path}`;
        actionRow.appendChild(pathSpan);
      }
      box.appendChild(actionRow);
      container.appendChild(box);
      return;
    }

    const box = document.createElement("div");
    box.className = "inline-callout callout-warn";
    box.textContent =
      data.note || "Live desktop capture is not enabled in this build. Switch to Synthetic Test Pattern to verify streaming.";
    container.appendChild(box);
  }

  function buildDisplayCard({ id, title, meta, checked }) {
    const label = document.createElement("label");
    label.className = "display-card";

    const input = document.createElement("input");
    input.type = "radio";
    input.name = "displayChoice";
    input.value = id;
    input.checked = checked;
    input.addEventListener("change", () => {
      selectedDisplayId = id;
      setDirty(true);
    });

    const textWrap = document.createElement("span");
    const t = document.createElement("span");
    t.className = "display-card-title";
    t.textContent = title;
    const m = document.createElement("span");
    m.className = "display-card-meta";
    m.textContent = meta;
    textWrap.appendChild(t);
    textWrap.appendChild(m);

    label.appendChild(input);
    label.appendChild(textWrap);
    return label;
  }

  function renderStatus(snap) {
    lastStatus = snap;

    const plat = snap.platform === "windows"
      ? "Windows"
      : snap.platform === "linux"
        ? "Linux"
        : "Generic";
    els.platformText.textContent = plat;
    els.portalTokenPathField.hidden = snap.platform !== "linux";

    if (!snap.features?.synthetic_mode) {
      els.sourceSynthetic.disabled = true;
    }
    if (!snap.features?.linux_capture && !snap.features?.windows_capture) {
      els.sourceLive.disabled = true;
    }

    if (!formHydrated && snap.config) {
      applyConfigToForm(snap.config);
      formHydrated = true;
      setDirty(false);
    }

    const stateMap = {
      stopped: {
        cls: "badge badge-neutral",
        glyph: "■",
        label: "Stopped",
        desc: "Choose your screen and settings below, then press Start Streaming.",
        btnCls: "btn btn-primary btn-lg",
        btnGlyph: "▶",
        btnText: "Start Streaming",
        btnDisabled: false,
      },
      starting: {
        cls: "badge badge-warn",
        glyph: "◐",
        label: "Starting…",
        desc: "Opening capture and network listeners. On Wayland, approve the system screen picker if prompted.",
        btnCls: "btn btn-danger btn-lg",
        btnGlyph: "■",
        btnText: "Cancel / Stop",
        btnDisabled: false,
      },
      waiting_for_viewer: {
        cls: "badge badge-info",
        glyph: "●",
        label: "Waiting for Viewer",
        desc: "Ready! Open one of the URLs below on your LG webOS TV or browser. Capture begins automatically when it connects.",
        btnCls: "btn btn-danger btn-lg",
        btnGlyph: "■",
        btnText: "Stop Streaming",
        btnDisabled: false,
      },
      streaming: {
        cls: "badge badge-sage",
        glyph: "●",
        label: "Streaming Live",
        desc: "A viewer is connected and receiving video and audio.",
        btnCls: "btn btn-danger btn-lg",
        btnGlyph: "■",
        btnText: "Stop Streaming",
        btnDisabled: false,
      },
      stopping: {
        cls: "badge badge-warn",
        glyph: "◑",
        label: "Stopping…",
        desc: "Closing WebRTC session and releasing capture resources cleanly.",
        btnCls: "btn btn-secondary btn-lg",
        btnGlyph: "…",
        btnText: "Stopping…",
        btnDisabled: true,
      },
      error: {
        cls: "badge badge-error",
        glyph: "!",
        label: "Error",
        desc: "Streaming stopped due to an error. Check the message above, adjust settings if needed, and try again.",
        btnCls: "btn btn-primary btn-lg",
        btnGlyph: "▶",
        btnText: "Start Streaming",
        btnDisabled: false,
      },
    };

    const view = stateMap[snap.state] || stateMap.stopped;
    els.statusBadge.className = view.cls;
    els.statusGlyph.textContent = view.glyph;
    els.statusText.textContent = view.label;
    els.stateDescription.textContent = view.desc;
    els.primaryToggleBtn.className = view.btnCls;
    els.primaryBtnGlyph.textContent = view.btnGlyph;
    els.primaryBtnText.textContent = view.btnText;
    els.primaryToggleBtn.disabled = view.btnDisabled;

    if (snap.state === "error" && snap.last_error) {
      showError("Streaming could not start", snap.last_error);
    }

    // Viewer URLs
    const allUrls = [
      ...(snap.https_urls || []).map((u) => ({ url: u, tag: "HTTPS (recommended for LG TV)" })),
      ...(snap.http_urls || []).map((u) => ({ url: u, tag: "HTTP" })),
    ];
    const showLinks =
      (snap.state === "waiting_for_viewer" || snap.state === "streaming") && allUrls.length > 0;
    els.viewerLinksPanel.hidden = !showLinks;
    els.keyframeBtn.disabled = snap.state !== "streaming";

    if (els.pairingTokenRow && els.activePairingToken) {
      const tok = snap.active_auth_token || "";
      els.pairingTokenRow.hidden = !(showLinks && tok);
      els.activePairingToken.textContent = tok;
    }

    if (showLinks) {
      els.viewerUrlsList.innerHTML = "";
      for (const entry of allUrls) {
        const row = document.createElement("div");
        row.className = "url-row";

        const info = document.createElement("div");
        const link = document.createElement("a");
        link.className = "url-row-link";
        link.href = entry.url;
        link.target = "_blank";
        link.rel = "noopener";
        link.textContent = entry.url;
        const tag = document.createElement("div");
        tag.className = "field-help";
        tag.textContent = entry.tag;
        info.appendChild(link);
        info.appendChild(tag);

        const acts = document.createElement("div");
        acts.className = "url-row-actions";
        const copyBtn = document.createElement("button");
        copyBtn.type = "button";
        copyBtn.className = "btn btn-secondary btn-compact";
        copyBtn.textContent = "Copy URL";
        copyBtn.addEventListener("click", async () => {
          try {
            await navigator.clipboard.writeText(entry.url);
            showToast(`Copied ${entry.url}`);
          } catch {
            showToast("Copy blocked by browser — select the URL text to copy.");
          }
        });
        acts.appendChild(copyBtn);

        row.appendChild(info);
        row.appendChild(acts);
        els.viewerUrlsList.appendChild(row);
      }

      if (snap.metrics_url) {
        els.openMetricsLink.href = snap.metrics_url;
        els.openMetricsLink.hidden = false;
      } else {
        els.openMetricsLink.hidden = true;
      }
    }

    // Telemetry KPIs
    const t = snap.telemetry || {};
    const fmtMs = (v) => (typeof v === "number" && v > 0 ? `${v.toFixed(2)} ms` : "—");
    els.kpiCapture.textContent = fmtMs(t.capture_ms_p95);
    els.kpiEncode.textContent = fmtMs(t.encode_ms_p95);
    els.kpiPacketize.textContent = fmtMs(t.packetize_ms_p95);
    els.kpiBitrate.textContent =
      t.current_bitrate_kbps > 0 ? `${(t.current_bitrate_kbps / 1000).toFixed(1)} Mbps` : "—";
    els.kpiProfile.textContent = `Profile: ${t.profile_level_id || "—"}`;
    if (snap.state === "streaming") {
      els.kpiZeroCopy.textContent = t.zero_copy_active ? "Zero-copy" : "SHM / CPU";
      els.kpiFrames.textContent = `Captured: ${t.video_frames_captured || 0}`;
      const drops = (t.video_frames_dropped || 0) + (t.video_packets_dropped || 0);
      els.kpiDrops.textContent = `${drops} / ${(t.rtcp_packet_loss_pct || 0).toFixed(1)}%`;
      els.kpiRtt.textContent = `RTT: ${t.rtcp_rtt_ms > 0 ? t.rtcp_rtt_ms.toFixed(1) + " ms" : "—"}`;
      els.activeEncoderChip.className = "badge badge-sage";
      els.activeEncoderText.textContent = t.active_encoder || snap.mode_label || "Active";
    } else {
      els.kpiZeroCopy.textContent = "—";
      els.kpiFrames.textContent = "Frames: 0";
      els.kpiDrops.textContent = "—";
      els.kpiRtt.textContent = "RTT: —";
      els.activeEncoderChip.className = "badge badge-neutral";
      els.activeEncoderText.textContent =
        snap.state === "waiting_for_viewer" ? "Waiting for viewer" : "Encoder idle";
    }
  }

  async function refreshStatus() {
    try {
      const snap = await apiGet("/api/status");
      renderStatus(snap);
    } catch (err) {
      els.statusBadge.className = "badge badge-error";
      els.statusGlyph.textContent = "!";
      els.statusText.textContent = "Disconnected";
      els.stateDescription.textContent =
        "Lost connection to the local GHostDMI host daemon. Restart ghostdmi --ui and reload this page.";
    }
  }

  async function refreshDisplays() {
    try {
      const data = await apiGet("/api/displays");
      renderDisplays(data);
    } catch (err) {
      els.displayContent.innerHTML =
        '<div class="inline-callout callout-warn">Could not query displays. Make sure ghostdmi is still running locally.</div>';
    }
  }

  let lastFirewall = null;

  function renderFirewall(fw) {
    lastFirewall = fw;
    if (fw.managed_active) {
      els.firewallBadge.className = "badge badge-sage";
      els.firewallGlyph.textContent = "●";
      els.firewallStatusText.textContent = "Open (GHOSTDMI-MANAGED)";
    } else if (fw.backend === "ufw" && fw.available) {
      els.firewallBadge.className = fw.needs_allow_non_lan && els.lanOnly.checked
        ? "badge badge-warn"
        : "badge badge-info";
      els.firewallGlyph.textContent = fw.needs_allow_non_lan && els.lanOnly.checked ? "!" : "■";
      els.firewallStatusText.textContent =
        fw.needs_allow_non_lan && els.lanOnly.checked
          ? "Needs non-LAN opt-in"
          : "ufw ready";
    } else if (fw.platform === "windows" && fw.available) {
      els.firewallBadge.className = "badge badge-info";
      els.firewallGlyph.textContent = "■";
      els.firewallStatusText.textContent = "Windows Firewall (UAC ready)";
    } else if (fw.platform === "windows") {
      els.firewallBadge.className = "badge badge-info";
      els.firewallGlyph.textContent = "■";
      els.firewallStatusText.textContent = "Windows Firewall (manual)";
    } else {
      els.firewallBadge.className = "badge badge-neutral";
      els.firewallGlyph.textContent = "■";
      els.firewallStatusText.textContent = "Not managed";
    }

    els.firewallSubnets.innerHTML = "";
    for (const s of fw.subnets || []) {
      const chip = document.createElement("span");
      chip.className = s.is_rfc1918 ? "badge badge-sage" : "badge badge-warn";
      chip.textContent = `${s.cidr} (${s.iface}) — ${s.is_rfc1918 ? "RFC1918 LAN" : "Non-RFC1918 local"}`;
      els.firewallSubnets.appendChild(chip);
    }

    if (fw.needs_allow_non_lan && els.lanOnly.checked) {
      const names = (fw.subnets || [])
        .filter((s) => !s.is_rfc1918)
        .map((s) => s.cidr)
        .join(", ");
      els.firewallNonLanText.textContent =
        `Your active subnet (${names}) is outside 10.x / 172.16–31.x / 192.168.x. Uncheck "Restrict to Home Network" in Advanced (or confirm when opening firewall ports) so your TV can connect.`;
      els.firewallNonLanCallout.hidden = false;
    } else {
      els.firewallNonLanCallout.hidden = true;
    }

    if (fw.last_error) {
      els.firewallErrorText.textContent = fw.last_error;
      els.firewallErrorCallout.hidden = false;
    } else {
      els.firewallErrorCallout.hidden = true;
    }

    els.firewallLinuxControls.hidden = !fw.available || (fw.platform !== "linux" && fw.platform !== "windows");
    els.openFirewallBtn.disabled = !fw.pkexec_available;
    els.closeFirewallBtn.disabled = !fw.pkexec_available;

    const cmd = fw.managed_active ? fw.manual_close_cmd : fw.manual_open_cmd;
    if (cmd && (fw.platform === "windows" || !fw.pkexec_available || fw.last_error)) {
      els.firewallManualCmd.textContent = cmd;
      els.firewallManualBox.hidden = false;
    } else {
      els.firewallManualBox.hidden = true;
    }
  }

  async function refreshFirewall() {
    try {
      const fw = await apiGet("/api/firewall");
      renderFirewall(fw);
    } catch {
      els.firewallBadge.className = "badge badge-neutral";
      els.firewallStatusText.textContent = "Unavailable";
    }
  }

  async function handleOpenFirewall() {
    let allowNonLan = !els.lanOnly.checked;
    if (lastFirewall?.needs_allow_non_lan && els.lanOnly.checked) {
      const ok = await confirmAction(
        "Allow your non-RFC1918 local subnet?",
        "Your detected Wi-Fi/campus subnet is outside standard private home LAN ranges (10.x, 172.16–31.x, 192.168.x). Include it in the temporary ufw rule and uncheck Restrict to Home Network?",
        "Include Local Subnet & Open"
      );
      if (!ok) return;
      allowNonLan = true;
      els.lanOnly.checked = false;
      els.nonLanWarning.hidden = false;
      await apiPost("/api/config", readConfigFromForm());
    }
    showToast("Waiting for OS authentication prompt…");
    const { data } = await apiPost("/api/firewall/open", {
      allow_non_rfc1918: allowNonLan,
    });
    if (!data.ok) {
      showError("Firewall ports were not opened", data.message || "Authentication failed or cancelled.");
    } else {
      clearError();
      showToast(data.message || "Firewall ports opened.");
    }
    await refreshFirewall();
  }

  async function handleCloseFirewall() {
    showToast("Removing GHOSTDMI-MANAGED firewall rules…");
    const { data } = await apiPost("/api/firewall/close", {});
    if (!data.ok) {
      showError("Could not close firewall rules", data.message || "Authentication failed or cancelled.");
    } else {
      clearError();
      showToast(data.message || "Firewall rules closed.");
    }
    await refreshFirewall();
  }

  async function handleStartOrStop() {
    if (!lastStatus) return;
    if (lastStatus.state === "streaming") {
      const ok = await confirmAction(
        "Stop active stream?",
        "A viewer is currently connected and will lose video and audio until you start again.",
        "Stop Streaming"
      );
      if (!ok) return;
    }

    if (
      lastStatus.state === "starting" ||
      lastStatus.state === "waiting_for_viewer" ||
      lastStatus.state === "streaming"
    ) {
      clearError();
      const { data } = await apiPost("/api/stop", {});
      if (!data.ok) {
        showError("Could not stop stream", data.message || "Unexpected error.");
      } else {
        showToast("Streaming stopped.");
      }
      await refreshStatus();
      return;
    }

    clearError();
    const cfg = readConfigFromForm();
    if (!validateForm(cfg)) {
      return;
    }
    const { status, data } = await apiPost("/api/start", cfg);
    if (!data.ok) {
      const uiField = mapServerErrorField(data.error_field);
      setFieldError(uiField, data.message);
      showError("Could not start stream", data.message || `Server returned HTTP ${status}.`);
      return;
    }
    setDirty(false);
    showToast("Starting stream…");
    await refreshStatus();
  }

  async function handleSaveSettings(ev) {
    ev.preventDefault();
    clearError();
    const cfg = readConfigFromForm();
    if (!validateForm(cfg)) {
      return;
    }
    const { data } = await apiPost("/api/config", cfg);
    if (!data.ok) {
      const uiField = mapServerErrorField(data.error_field);
      setFieldError(uiField, data.message);
      showError("Settings were not applied", data.message || "Check highlighted fields.");
      return;
    }
    setDirty(false);
    showToast(
      lastStatus && lastStatus.state !== "stopped" && lastStatus.state !== "error"
        ? "Settings saved. Restart streaming to apply changes."
        : "Settings saved."
    );
  }

  async function handleResetPortalToken() {
    const ok = await confirmAction(
      "Reset saved screen permission?",
      "Next time you press Start Streaming, your Linux desktop will open the screen/window picker so you can choose a new source.",
      "Reset Permission"
    );
    if (!ok) return;
    clearError();
    const { data } = await apiPost("/api/portal/reset-token", {
      portal_token_path: els.portalTokenPath.value.trim(),
    });
    if (!data.ok) {
      showError("Could not reset screen permission", data.message || "Check permissions and try again.");
      return;
    }
    showToast("Saved screen permission cleared. You will be prompted on next Start.");
    await refreshDisplays();
  }

  // Event wiring
  els.primaryToggleBtn.addEventListener("click", handleStartOrStop);
  els.settingsForm.addEventListener("submit", handleSaveSettings);
  els.dismissErrorBtn.addEventListener("click", clearError);
  els.refreshDisplaysBtn.addEventListener("click", async () => {
    await refreshDisplays();
    showToast("Display list refreshed.");
  });

  els.keyframeBtn.addEventListener("click", async () => {
    const { data } = await apiPost("/api/keyframe", {});
    showToast(data.ok ? "Keyframe requested." : data.message || "No active viewer.");
  });

  els.sourceLive.addEventListener("change", () => {
    updateSourceVisibility();
    setDirty(true);
  });
  els.sourceSynthetic.addEventListener("change", () => {
    updateSourceVisibility();
    setDirty(true);
  });

  els.resPreset.addEventListener("change", () => {
    const v = els.resPreset.value;
    if (v !== "custom") {
      const [w, h] = v.split("x");
      els.width.value = w;
      els.height.value = h;
      setFieldError("width", "");
      setFieldError("height", "");
      setDirty(true);
    }
  });
  els.width.addEventListener("input", () => {
    syncPresetFromDimensions();
    setDirty(true);
  });
  els.height.addEventListener("input", () => {
    syncPresetFromDimensions();
    setDirty(true);
  });

  els.bitrateRange.addEventListener("input", () => {
    els.bitrateNumber.value = els.bitrateRange.value;
    setDirty(true);
  });
  els.bitrateNumber.addEventListener("input", () => {
    const val = parseInt(els.bitrateNumber.value, 10);
    if (Number.isInteger(val)) {
      els.bitrateRange.value = Math.min(50000, Math.max(500, val));
    }
    setDirty(true);
  });

  els.enableHttp.addEventListener("change", () => {
    els.httpPort.disabled = !els.enableHttp.checked;
    setDirty(true);
  });
  els.enableTls.addEventListener("change", () => {
    els.httpsPort.disabled = !els.enableTls.checked;
    setDirty(true);
  });
  els.lanOnly.addEventListener("change", () => {
    els.nonLanWarning.hidden = els.lanOnly.checked;
    if (lastFirewall) renderFirewall(lastFirewall);
    setDirty(true);
  });

  els.openFirewallBtn?.addEventListener("click", handleOpenFirewall);
  els.closeFirewallBtn?.addEventListener("click", handleCloseFirewall);
  els.refreshFirewallBtn?.addEventListener("click", async () => {
    await refreshFirewall();
    showToast("Network subnets refreshed.");
  });
  els.copyFirewallCmdBtn?.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(els.firewallManualCmd.textContent || "");
      showToast("Copied firewall command.");
    } catch {
      showToast("Copy blocked by browser — select the command text to copy.");
    }
  });
  els.copyPairingTokenBtn?.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(els.activePairingToken.textContent || "");
      showToast("Copied pairing token.");
    } catch {
      showToast("Copy blocked by browser — select the token text to copy.");
    }
  });
  els.requireAuth?.addEventListener("change", () => {
    els.noAuthWarning.hidden = els.requireAuth.checked;
    els.authToken.disabled = !els.requireAuth.checked;
    setDirty(true);
  });
  els.authToken?.addEventListener("change", () => setDirty(true));
  els.allowTakeover?.addEventListener("change", () => setDirty(true));
  els.manageFirewall?.addEventListener("change", () => setDirty(true));

  for (const id of [
    "audioEnabled",
    "audioTarget",
    "fps",
    "profile",
    "encoder",
    "forceShm",
    "bindAddress",
    "httpPort",
    "httpsPort",
    "rtcPortBegin",
    "rtcPortEnd",
    "durationSec",
    "webDir",
    "portalTokenPath",
  ]) {
    document.getElementById(id)?.addEventListener("change", () => setDirty(true));
  }

  els.resetDefaultsBtn.addEventListener("click", () => {
    const previous = readConfigFromForm();
    const target = {
      ...DEFAULT_CONFIG,
      web_dir: previous.web_dir || "web",
      synthetic: lastStatus?.features?.linux_capture || lastStatus?.features?.windows_capture ? false : true,
    };
    applyConfigToForm(target);
    clearFieldErrors();
    setDirty(true);
    showToast("Defaults restored.", () => {
      applyConfigToForm(previous);
      showToast("Previous settings restored.");
    });
  });

  els.toastUndoBtn.addEventListener("click", () => {
    if (undoCallback) {
      const fn = undoCallback;
      undoCallback = null;
      els.toast.hidden = true;
      fn();
    }
  });
  els.toastCloseBtn.addEventListener("click", () => {
    els.toast.hidden = true;
    undoCallback = null;
  });

  // Keyboard shortcuts (power-user efficiency per Nielsen #7)
  document.addEventListener("keydown", (ev) => {
    if (ev.altKey && !ev.ctrlKey && !ev.metaKey && ev.key.toLowerCase() === "s") {
      ev.preventDefault();
      handleStartOrStop();
    } else if (ev.altKey && !ev.ctrlKey && !ev.metaKey && ev.key.toLowerCase() === "r") {
      ev.preventDefault();
      refreshDisplays();
    }
  });

  // Initial load + 1s polling
  refreshStatus().then(() => {
    refreshDisplays();
    refreshFirewall();
  });
  pollTimer = setInterval(refreshStatus, 1000);
  window.addEventListener("beforeunload", () => {
    if (pollTimer) clearInterval(pollTimer);
  });
})();
