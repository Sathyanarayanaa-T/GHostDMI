(() => {
  "use strict";

  const CSRF_TOKEN =
    document.querySelector('meta[name="ghostdmi-csrf"]')?.getAttribute("content") || "";

  const THEME_STORAGE_KEY = "ghostdmi-theme";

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

  const VIEW_TITLES = {
    overview: "Overview",
    display: "Display & Quality",
    network: "Network & Access",
    advanced: "Advanced",
  };

  const FIELD_VIEW_MAP = {
    width: "display",
    height: "display",
    fps: "display",
    bitrateNumber: "display",
    audioTarget: "display",
    authToken: "network",
    bindAddress: "advanced",
    httpPort: "advanced",
    httpsPort: "advanced",
    rtcPortBegin: "advanced",
    rtcPortEnd: "advanced",
    durationSec: "advanced",
    webDir: "advanced",
    portalTokenPath: "advanced",
  };

  const els = {
    // Navigation & Chrome
    navTabs: Array.from(document.querySelectorAll(".nav-item[data-view]")),
    viewPanels: Array.from(document.querySelectorAll(".view-panel")),
    viewTitle: document.getElementById("viewTitle"),
    platformText: document.getElementById("platformText"),
    themeToggleBtn: document.getElementById("themeToggleBtn"),
    themeToggleLabel: document.getElementById("themeToggleLabel"),
    helpBtn: document.getElementById("helpBtn"),
    helpDialog: document.getElementById("helpDialog"),
    helpCloseBtn: document.getElementById("helpCloseBtn"),

    // Header status & CTA
    statusBadge: document.getElementById("statusBadge"),
    statusGlyph: document.getElementById("statusGlyph"),
    statusText: document.getElementById("statusText"),
    primaryToggleBtn: document.getElementById("primaryToggleBtn"),
    primaryBtnIconPlay: document.getElementById("primaryBtnIconPlay"),
    primaryBtnIconStop: document.getElementById("primaryBtnIconStop"),
    primaryBtnText: document.getElementById("primaryBtnText"),

    // Error banner
    errorBanner: document.getElementById("errorBanner"),
    errorTitle: document.getElementById("errorTitle"),
    errorMessage: document.getElementById("errorMessage"),
    dismissErrorBtn: document.getElementById("dismissErrorBtn"),

    // Overview
    stateDescription: document.getElementById("stateDescription"),
    editSettingsJumpBtn: document.getElementById("editSettingsJumpBtn"),
    summaryCapture: document.getElementById("summaryCapture"),
    summaryVideo: document.getElementById("summaryVideo"),
    summaryAudio: document.getElementById("summaryAudio"),
    summaryNetwork: document.getElementById("summaryNetwork"),
    viewerLinksPanel: document.getElementById("viewerLinksPanel"),
    pairingTokenRow: document.getElementById("pairingTokenRow"),
    activePairingToken: document.getElementById("activePairingToken"),
    copyPairingTokenBtn: document.getElementById("copyPairingTokenBtn"),
    viewerUrlsList: document.getElementById("viewerUrlsList"),
    keyframeBtn: document.getElementById("keyframeBtn"),
    openMetricsLink: document.getElementById("openMetricsLink"),
    quickCaptureContent: document.getElementById("quickCaptureContent"),
    quickCaptureTechDetails: document.getElementById("quickCaptureTechDetails"),
    overviewPortalTokenPath: document.getElementById("overviewPortalTokenPath"),
    overviewRefreshDisplaysBtn: document.getElementById("overviewRefreshDisplaysBtn"),

    // Telemetry
    telemetryPanel: document.getElementById("telemetryPanel"),
    telemetrySubtitle: document.getElementById("telemetrySubtitle"),
    activeEncoderChip: document.getElementById("activeEncoderChip"),
    activeEncoderText: document.getElementById("activeEncoderText"),
    kpiCaptureCard: document.getElementById("kpiCaptureCard"),
    kpiEncodeCard: document.getElementById("kpiEncodeCard"),
    kpiPacketizeCard: document.getElementById("kpiPacketizeCard"),
    kpiCapture: document.getElementById("kpiCapture"),
    kpiEncode: document.getElementById("kpiEncode"),
    kpiPacketize: document.getElementById("kpiPacketize"),
    kpiBitrate: document.getElementById("kpiBitrate"),
    kpiProfile: document.getElementById("kpiProfile"),
    kpiZeroCopy: document.getElementById("kpiZeroCopy"),
    kpiFrames: document.getElementById("kpiFrames"),
    kpiDrops: document.getElementById("kpiDrops"),
    kpiRtt: document.getElementById("kpiRtt"),

    // Form & Display/Quality
    settingsForm: document.getElementById("settingsForm"),
    sourceLive: document.getElementById("sourceLive"),
    sourceSynthetic: document.getElementById("sourceSynthetic"),
    syntheticNote: document.getElementById("syntheticNote"),
    displaySection: document.getElementById("displaySection"),
    displayContent: document.getElementById("displayContent"),
    refreshDisplaysBtn: document.getElementById("refreshDisplaysBtn"),
    audioEnabled: document.getElementById("audioEnabled"),
    audioTargetRow: document.getElementById("audioTargetRow"),
    audioTarget: document.getElementById("audioTarget"),
    resPreset: document.getElementById("resPreset"),
    resReadonlyBadge: document.getElementById("resReadonlyBadge"),
    customDimsRow: document.getElementById("customDimsRow"),
    width: document.getElementById("width"),
    height: document.getElementById("height"),
    fpsRadios: Array.from(document.querySelectorAll('input[name="fpsPreset"]')),
    fpsCustomRadio: document.getElementById("fpsCustom"),
    customFpsRow: document.getElementById("customFpsRow"),
    fps: document.getElementById("fps"),
    bitrateRange: document.getElementById("bitrateRange"),
    bitrateNumber: document.getElementById("bitrateNumber"),
    bitrateMbpsReadout: document.getElementById("bitrateMbpsReadout"),
    bitratePresetBtns: Array.from(document.querySelectorAll(".pill-btn[data-bitrate]")),
    encodingDrawer: document.getElementById("encodingDrawer"),
    encodingSummaryMeta: document.getElementById("encodingSummaryMeta"),
    profile: document.getElementById("profile"),
    encoder: document.getElementById("encoder"),

    // Network & Access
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
    requireAuth: document.getElementById("requireAuth"),
    noAuthWarning: document.getElementById("noAuthWarning"),
    authTokenRow: document.getElementById("authTokenRow"),
    authToken: document.getElementById("authToken"),
    lanOnly: document.getElementById("lanOnly"),
    nonLanWarning: document.getElementById("nonLanWarning"),
    allowTakeover: document.getElementById("allowTakeover"),

    // Advanced
    bindAddress: document.getElementById("bindAddress"),
    enableHttp: document.getElementById("enableHttp"),
    httpPort: document.getElementById("httpPort"),
    enableTls: document.getElementById("enableTls"),
    httpsPort: document.getElementById("httpsPort"),
    rtcPortBegin: document.getElementById("rtcPortBegin"),
    rtcPortEnd: document.getElementById("rtcPortEnd"),
    forceShm: document.getElementById("forceShm"),
    durationSec: document.getElementById("durationSec"),
    webDir: document.getElementById("webDir"),
    portalTokenPath: document.getElementById("portalTokenPath"),
    portalTokenPathField: document.getElementById("portalTokenPathField"),
    resetDefaultsBtn: document.getElementById("resetDefaultsBtn"),

    // Floating Save Bar
    saveBar: document.getElementById("saveBar"),
    saveDraftBtn: document.getElementById("saveDraftBtn"),
    discardDraftBtn: document.getElementById("discardDraftBtn"),
    unsavedIndicator: document.getElementById("unsavedIndicator"),

    // Toast & Dialogs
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

  let activeView = "overview";
  let lastStatus = null;
  let lastDisplays = null;
  let lastFirewall = null;
  let formHydrated = false;
  let savedConfigSnapshot = null;
  let dirty = false;
  let selectedDisplayId = "";
  let toastTimer = null;
  let undoCallback = null;
  let pollTimer = null;

  /* ---------------- Theme ---------------- */
  function getEffectiveTheme() {
    const explicit = document.documentElement.getAttribute("data-theme");
    if (explicit === "dark" || explicit === "light") return explicit;
    return window.matchMedia?.("(prefers-color-scheme: dark)").matches ? "dark" : "light";
  }

  function applyTheme(theme) {
    if (theme === "dark" || theme === "light") {
      document.documentElement.setAttribute("data-theme", theme);
    } else {
      document.documentElement.removeAttribute("data-theme");
    }
    const isDark = getEffectiveTheme() === "dark";
    els.themeToggleLabel.textContent = isDark ? "Light" : "Dark";
    els.themeToggleBtn.setAttribute(
      "aria-label",
      isDark ? "Switch to light theme" : "Switch to dark theme"
    );
  }

  try {
    const storedTheme = localStorage.getItem(THEME_STORAGE_KEY);
    applyTheme(storedTheme === "dark" || storedTheme === "light" ? storedTheme : null);
  } catch {
    applyTheme(null);
  }

  els.themeToggleBtn.addEventListener("click", () => {
    const next = getEffectiveTheme() === "dark" ? "light" : "dark";
    applyTheme(next);
    try {
      localStorage.setItem(THEME_STORAGE_KEY, next);
    } catch {
      // Ignore storage failures in restricted contexts.
    }
  });

  window.matchMedia?.("(prefers-color-scheme: dark)").addEventListener?.("change", () => {
    if (!document.documentElement.getAttribute("data-theme")) {
      applyTheme(null);
    }
  });

  /* ---------------- Navigation ---------------- */
  function switchView(viewName, focusTab = false) {
    if (!VIEW_TITLES[viewName]) return;
    activeView = viewName;
    els.viewTitle.textContent = VIEW_TITLES[viewName];

    for (const tab of els.navTabs) {
      const selected = tab.dataset.view === viewName;
      tab.setAttribute("aria-selected", selected ? "true" : "false");
      if (selected && focusTab) tab.focus();
    }

    for (const panel of els.viewPanels) {
      panel.hidden = panel.id !== `view-${viewName}`;
    }
  }

  for (const tab of els.navTabs) {
    tab.addEventListener("click", () => switchView(tab.dataset.view));
    tab.addEventListener("keydown", (ev) => {
      const idx = els.navTabs.indexOf(tab);
      if (ev.key === "ArrowDown" || ev.key === "ArrowRight") {
        ev.preventDefault();
        switchView(els.navTabs[(idx + 1) % els.navTabs.length].dataset.view, true);
      } else if (ev.key === "ArrowUp" || ev.key === "ArrowLeft") {
        ev.preventDefault();
        switchView(
          els.navTabs[(idx - 1 + els.navTabs.length) % els.navTabs.length].dataset.view,
          true
        );
      }
    });
  }

  els.editSettingsJumpBtn.addEventListener("click", () => switchView("display"));

  /* ---------------- Help & Confirm Dialogs ---------------- */
  els.helpBtn.addEventListener("click", () => els.helpDialog.showModal());
  els.helpCloseBtn.addEventListener("click", () => els.helpDialog.close());
  els.helpDialog.addEventListener("click", (ev) => {
    if (ev.target === els.helpDialog) els.helpDialog.close();
  });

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

  els.confirmCancelBtn.addEventListener("click", () => els.confirmDialog.close("cancel"));
  els.confirmProceedBtn.addEventListener("click", () => els.confirmDialog.close("confirm"));
  els.confirmDialog.addEventListener("click", (ev) => {
    if (ev.target === els.confirmDialog) els.confirmDialog.close("cancel");
  });

  /* ---------------- Banners & Toasts ---------------- */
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
    if (toastTimer) clearTimeout(toastTimer);
    els.toastMessage.textContent = message;
    undoCallback = onUndo;
    els.toastUndoBtn.hidden = !onUndo;
    els.toast.hidden = false;
    toastTimer = setTimeout(() => {
      els.toast.hidden = true;
      undoCallback = null;
    }, onUndo ? 7000 : 3500);
  }

  /* ---------------- API Helpers ---------------- */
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

  /* ---------------- Validation ---------------- */
  function setFieldError(id, msg) {
    const errEl = document.getElementById(`${id}Error`);
    const inputEl = document.getElementById(id);
    if (errEl) errEl.textContent = msg || "";
    if (inputEl) {
      if (msg) inputEl.setAttribute("aria-invalid", "true");
      else inputEl.removeAttribute("aria-invalid");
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

  function isValidIpv4(ip) {
    const parts = ip.split(".");
    if (parts.length !== 4) return false;
    return parts.every((p) => /^\d{1,3}$/.test(p) && Number(p) >= 0 && Number(p) <= 255);
  }

  function revealField(id) {
    const view = FIELD_VIEW_MAP[id];
    if (view) switchView(view);
    if (id === "width" || id === "height") {
      els.resPreset.value = "custom";
      updateResolutionUI();
    } else if (id === "fps") {
      els.fpsCustomRadio.checked = true;
      updateFpsUI();
    }
  }

  function validateForm(cfg) {
    clearFieldErrors();
    let firstInvalidId = null;
    const err = (id, msg) => {
      setFieldError(id, msg);
      if (!firstInvalidId) firstInvalidId = id;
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
    }
    if (cfg.enable_http && (!Number.isInteger(cfg.http_port) || cfg.http_port < 0 || cfg.http_port > 65535)) {
      err("httpPort", "HTTP port must be 0–65535.");
    }
    if (cfg.enable_tls && (!Number.isInteger(cfg.https_port) || cfg.https_port < 0 || cfg.https_port > 65535)) {
      err("httpsPort", "HTTPS port must be 0–65535.");
    }
    if (cfg.enable_http && cfg.enable_tls && cfg.http_port !== 0 && cfg.http_port === cfg.https_port) {
      err("httpsPort", "HTTPS port must differ from HTTP port.");
    }
    if (!Number.isInteger(cfg.rtc_port_begin) || cfg.rtc_port_begin < 1 || cfg.rtc_port_begin > 65535) {
      err("rtcPortBegin", "UDP start port must be 1–65535.");
    }
    if (!Number.isInteger(cfg.rtc_port_end) || cfg.rtc_port_end < 1 || cfg.rtc_port_end > 65535) {
      err("rtcPortEnd", "UDP end port must be 1–65535.");
    }
    if (cfg.rtc_port_begin > cfg.rtc_port_end) {
      err("rtcPortEnd", "End port must be >= start port.");
    }
    if (!isValidIpv4(cfg.bind_address)) {
      err("bindAddress", "Enter a valid IPv4 address such as 0.0.0.0 or 127.0.0.1.");
    }
    if (cfg.duration_sec < 0 || cfg.duration_sec > 86400) {
      err("durationSec", "Auto-stop must be 0–86400 seconds.");
    }
    if (cfg.auth_token && (/[\s?&#]/.test(cfg.auth_token) || cfg.auth_token.length > 128)) {
      err("authToken", "Token must be <= 128 chars with no spaces, ?, &, or #.");
    }

    if (firstInvalidId) {
      revealField(firstInvalidId);
      document.getElementById(firstInvalidId)?.focus();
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

  /* ---------------- Conditional UI & Summaries ---------------- */
  function updateResolutionUI() {
    const isCustom = els.resPreset.value === "custom";
    els.customDimsRow.hidden = !isCustom;
    els.resReadonlyBadge.hidden = isCustom;
    els.resReadonlyBadge.textContent = `${els.width.value || "?"} × ${els.height.value || "?"}`;
  }

  function syncPresetFromDimensions() {
    const key = `${els.width.value}x${els.height.value}`;
    if (["1280x720", "1920x1080", "2560x1440", "3840x2160"].includes(key)) {
      els.resPreset.value = key;
    } else {
      els.resPreset.value = "custom";
    }
    updateResolutionUI();
  }

  function updateFpsUI() {
    const isCustom = els.fpsCustomRadio.checked;
    els.customFpsRow.hidden = !isCustom;
  }

  function syncFpsPresetFromValue(fpsVal) {
    const str = String(fpsVal);
    if (str === "30" || str === "60" || str === "120") {
      const radio = document.getElementById(`fps${str}`);
      if (radio) radio.checked = true;
    } else {
      els.fpsCustomRadio.checked = true;
    }
    updateFpsUI();
  }

  function updateBitrateUI() {
    const kbps = parseInt(els.bitrateNumber.value, 10) || 0;
    els.bitrateMbpsReadout.textContent = `${(kbps / 1000).toFixed(1)} Mbps`;
    for (const btn of els.bitratePresetBtns) {
      btn.classList.toggle("active", parseInt(btn.dataset.bitrate, 10) === kbps);
    }
  }

  function updateEncodingSummaryMeta() {
    const encLabels = {
      auto: "Auto",
      nvenc: "NVENC",
      vaapi: "VA-API",
      amf: "AMF",
      qsv: "QSV",
      libx264: "libx264",
    };
    const profLabels = {
      auto: "Auto",
      "64002a": "High L4.2",
      "4d002a": "Main L4.2",
      "42e02a": "Baseline L4.2",
      "42e028": "Baseline L4.0",
    };
    els.encodingSummaryMeta.textContent =
      `Encoder: ${encLabels[els.encoder.value] || els.encoder.value} · H.264 ${profLabels[els.profile.value] || els.profile.value}`;
  }

  function updateOverviewSummary() {
    const isSynth = els.sourceSynthetic.checked;
    els.summaryCapture.textContent = isSynth ? "Test Pattern" : "Live Desktop";

    const w = parseInt(els.width.value, 10);
    const h = parseInt(els.height.value, 10);
    let resLabel = `${w}×${h}`;
    if (w === 1280 && h === 720) resLabel = "720p";
    else if (w === 1920 && h === 1080) resLabel = "1080p";
    else if (w === 2560 && h === 1440) resLabel = "1440p";
    else if (w === 3840 && h === 2160) resLabel = "4K";

    const mbps = ((parseInt(els.bitrateNumber.value, 10) || 0) / 1000).toFixed(
      (parseInt(els.bitrateNumber.value, 10) || 0) % 1000 === 0 ? 0 : 1
    );
    els.summaryVideo.textContent = `${resLabel} · ${els.fps.value || 60} FPS · ${mbps} Mbps`;
    els.summaryAudio.textContent = els.audioEnabled.checked ? "On" : "Off";

    if (!lastFirewall) {
      els.summaryNetwork.textContent = "Checking…";
    } else if (lastFirewall.managed_active) {
      els.summaryNetwork.textContent = "Firewall open";
    } else if (lastFirewall.backend === "ufw" && lastFirewall.available) {
      els.summaryNetwork.textContent =
        lastFirewall.needs_allow_non_lan && els.lanOnly.checked
          ? "Check subnet"
          : "Firewall ready";
    } else if (lastFirewall.subnets?.length) {
      els.summaryNetwork.textContent = lastFirewall.subnets[0].cidr;
    } else {
      els.summaryNetwork.textContent = "LAN ready";
    }
  }

  function updateSourceVisibility() {
    const isSynth = els.sourceSynthetic.checked;
    els.syntheticNote.hidden = !isSynth;
    if (isSynth) {
      const msg =
        '<div class="inline-callout callout-info">Synthetic Test Pattern generates a 1080p60 color-bar image and 440 Hz tone in memory — no display capture is required.</div>';
      els.displayContent.innerHTML = msg;
      els.quickCaptureContent.innerHTML = msg;
      els.quickCaptureTechDetails.hidden = true;
    } else if (lastDisplays) {
      renderDisplays(lastDisplays);
    }
    updateOverviewSummary();
  }

  function updateAudioVisibility() {
    els.audioTargetRow.hidden = !els.audioEnabled.checked;
    updateOverviewSummary();
  }

  function updateAuthVisibility() {
    const req = els.requireAuth.checked;
    els.noAuthWarning.hidden = req;
    els.authTokenRow.hidden = !req;
    els.authToken.disabled = !req;
  }

  /* ---------------- Dirty State Tracking ---------------- */
  const DIRTY_TAB_KEYS = {
    display: ["synthetic", "display_id", "no_audio", "audio_target", "width", "height", "fps", "bitrate_kbps", "profile", "encoder"],
    network: ["manage_firewall", "require_auth", "auth_token", "lan_only", "allow_takeover"],
    advanced: ["bind_address", "enable_http", "http_port", "enable_tls", "https_port", "rtc_port_begin", "rtc_port_end", "force_shm", "duration_sec", "web_dir", "portal_token_path"],
  };

  function updateDirtyState() {
    if (!savedConfigSnapshot) {
      dirty = false;
      els.saveBar.hidden = true;
      for (const tab of els.navTabs) {
        const dot = tab.querySelector(".nav-dirty-dot");
        if (dot) dot.hidden = true;
      }
      return;
    }
    const current = readConfigFromForm();
    let anyDirty = false;
    for (const [view, keys] of Object.entries(DIRTY_TAB_KEYS)) {
      const tabDirty = keys.some((k) => current[k] !== savedConfigSnapshot[k]);
      if (tabDirty) anyDirty = true;
      const tab = document.getElementById(`tab-${view}`);
      const dot = tab?.querySelector(".nav-dirty-dot");
      if (dot) dot.hidden = !tabDirty;
    }
    dirty = anyDirty;
    els.saveBar.hidden = !anyDirty;
    updateOverviewSummary();
  }

  /* ---------------- Form Hydration & Serialization ---------------- */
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
    syncFpsPresetFromValue(els.fps.value);
    els.profile.value = cfg.profile || "auto";
    els.encoder.value = cfg.encoder || "auto";
    const br = cfg.bitrate_kbps ?? 18000;
    els.bitrateNumber.value = br;
    els.bitrateRange.value = Math.min(50000, Math.max(500, br));
    updateBitrateUI();
    updateEncodingSummaryMeta();
    els.forceShm.checked = Boolean(cfg.force_shm);
    els.lanOnly.checked = cfg.lan_only !== false;
    els.nonLanWarning.hidden = els.lanOnly.checked;
    els.requireAuth.checked = cfg.require_auth !== false;
    els.authToken.value = cfg.auth_token || "";
    updateAuthVisibility();
    els.allowTakeover.checked = Boolean(cfg.allow_takeover);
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
    els.manageFirewall.checked = Boolean(cfg.manage_firewall);
    updateAudioVisibility();
    updateSourceVisibility();
    updateOverviewSummary();
  }

  function readConfigFromForm() {
    return {
      synthetic: els.sourceSynthetic.checked,
      enable_http: els.enableHttp.checked,
      enable_tls: els.enableTls.checked,
      lan_only: els.lanOnly.checked,
      require_auth: els.requireAuth.checked,
      allow_takeover: Boolean(els.allowTakeover.checked),
      auth_token: els.authToken.value.trim(),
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
      manage_firewall: Boolean(els.manageFirewall.checked),
    };
  }

  /* ---------------- Display Rendering ---------------- */
  function buildDisplayOption({ id, title, meta, checked, radioName }) {
    const label = document.createElement("label");
    label.className = "display-option";

    const input = document.createElement("input");
    input.type = "radio";
    input.name = radioName;
    input.value = id;
    input.checked = checked;
    input.addEventListener("change", () => {
      selectedDisplayId = id;
      if (lastDisplays) renderDisplays(lastDisplays);
      updateDirtyState();
    });

    const ring = document.createElement("span");
    ring.className = "display-radio";
    ring.setAttribute("aria-hidden", "true");

    const textWrap = document.createElement("span");
    const t = document.createElement("span");
    t.className = "display-option-title";
    t.textContent = title;
    const m = document.createElement("span");
    m.className = "display-option-meta tabular";
    m.textContent = meta;
    textWrap.appendChild(t);
    textWrap.appendChild(m);

    label.appendChild(input);
    label.appendChild(ring);
    label.appendChild(textWrap);
    return label;
  }

  function renderDisplayContentInto(container, data, radioName) {
    container.innerHTML = "";

    if (data.mode === "dxgi") {
      if (!data.displays || data.displays.length === 0) {
        const box = document.createElement("div");
        box.className = "inline-callout callout-warn";
        box.textContent =
          data.note || "No active monitors detected. Connect a display and click Refresh Displays.";
        container.appendChild(box);
        return;
      }

      const list = document.createElement("div");
      list.className = "display-options-list";
      list.setAttribute("role", "radiogroup");
      list.setAttribute("aria-label", "Choose monitor to stream");

      list.appendChild(
        buildDisplayOption({
          id: "",
          title: "Primary Monitor (Automatic)",
          meta: "Follows your Windows main display",
          checked: selectedDisplayId === "",
          radioName,
        })
      );

      for (const d of data.displays) {
        const label = d.is_primary ? `${d.id} (Primary)` : d.id;
        const meta = `${d.width} × ${d.height} · (${d.desktop_left}, ${d.desktop_top})${d.is_attached ? "" : " · detached"}`;
        list.appendChild(
          buildDisplayOption({
            id: d.id,
            title: label,
            meta,
            checked: selectedDisplayId.toLowerCase() === d.id.toLowerCase(),
            radioName,
          })
        );
      }
      container.appendChild(list);
      return;
    }

    if (data.mode === "portal") {
      const box = document.createElement("div");
      box.className = `inline-callout portal-callout ${data.portal_token_exists ? "callout-ok" : "callout-info"}`;

      const p = document.createElement("p");
      p.textContent = data.portal_token_exists
        ? "Screen permission is saved. Start Streaming will reuse your last selected screen or window."
        : "Wayland opens your desktop screen picker when you press Start Streaming.";
      box.appendChild(p);

      const resetBtn = document.createElement("button");
      resetBtn.type = "button";
      resetBtn.className = "btn btn-secondary btn-sm";
      resetBtn.textContent = "Choose Screen / Window Next Start";
      resetBtn.disabled = !data.portal_token_exists;
      resetBtn.addEventListener("click", handleResetPortalToken);
      box.appendChild(resetBtn);

      container.appendChild(box);
      return;
    }

    const box = document.createElement("div");
    box.className = "inline-callout callout-warn";
    box.textContent =
      data.note || "Live desktop capture is not enabled in this build. Switch to Test Pattern to verify streaming.";
    container.appendChild(box);
  }

  function renderDisplays(data) {
    lastDisplays = data;
    if (els.sourceSynthetic.checked) return;

    renderDisplayContentInto(els.displayContent, data, "displayChoice");
    renderDisplayContentInto(els.quickCaptureContent, data, "quickDisplayChoice");

    if (data.mode === "portal" && data.portal_token_path) {
      els.overviewPortalTokenPath.textContent = data.portal_token_path;
      els.quickCaptureTechDetails.hidden = false;
    } else {
      els.quickCaptureTechDetails.hidden = true;
    }
  }

  /* ---------------- Status & Telemetry Rendering ---------------- */
  function setKpiTone(card, value, goodMax) {
    card.classList.remove("kpi-good", "kpi-warn");
    if (typeof value !== "number" || value <= 0) return;
    card.classList.add(value <= goodMax ? "kpi-good" : "kpi-warn");
  }

  function renderStatus(snap) {
    lastStatus = snap;

    const plat =
      snap.platform === "windows" ? "Windows" : snap.platform === "linux" ? "Linux" : "Generic";
    els.platformText.textContent = plat;
    els.portalTokenPathField.hidden = snap.platform !== "linux";

    if (!snap.features?.synthetic_mode) els.sourceSynthetic.disabled = true;
    if (!snap.features?.linux_capture && !snap.features?.windows_capture) {
      els.sourceLive.disabled = true;
    }

    if (!formHydrated && snap.config) {
      applyConfigToForm(snap.config);
      savedConfigSnapshot = readConfigFromForm();
      formHydrated = true;
      updateDirtyState();
    }

    const isActive =
      snap.state === "starting" ||
      snap.state === "waiting_for_viewer" ||
      snap.state === "streaming";

    const stateMap = {
      stopped: {
        cls: "status-pill status-neutral",
        label: "Stopped",
        desc: "Choose a screen and settings, then press Start Streaming. Nothing leaves your PC until you start.",
        btnCls: "btn btn-primary",
        btnText: "Start Streaming",
        btnDisabled: false,
      },
      starting: {
        cls: "status-pill status-warn",
        label: "Starting…",
        desc: "Opening capture and network listeners. On Wayland, approve the system screen picker if prompted.",
        btnCls: "btn btn-danger-outline",
        btnText: "Stop Streaming",
        btnDisabled: false,
      },
      waiting_for_viewer: {
        cls: "status-pill status-info",
        label: "Waiting for Viewer",
        desc: "Ready. Open one of the URLs below on your LG webOS TV or browser.",
        btnCls: "btn btn-danger-outline",
        btnText: "Stop Streaming",
        btnDisabled: false,
      },
      streaming: {
        cls: "status-pill status-live",
        label: "Streaming Live",
        desc: "A viewer is connected and receiving video and audio.",
        btnCls: "btn btn-danger-outline",
        btnText: "Stop Streaming",
        btnDisabled: false,
      },
      stopping: {
        cls: "status-pill status-warn",
        label: "Stopping…",
        desc: "Closing WebRTC session and releasing capture resources cleanly.",
        btnCls: "btn btn-secondary",
        btnText: "Stopping…",
        btnDisabled: true,
      },
      error: {
        cls: "status-pill status-error",
        label: "Error",
        desc: "Streaming stopped due to an error. Check the message above and try again.",
        btnCls: "btn btn-primary",
        btnText: "Start Streaming",
        btnDisabled: false,
      },
    };

    const view = stateMap[snap.state] || stateMap.stopped;
    els.statusBadge.className = view.cls;
    els.statusText.textContent = view.label;
    els.stateDescription.textContent = view.desc;
    els.primaryToggleBtn.className = view.btnCls;
    els.primaryBtnIconPlay.hidden = isActive;
    els.primaryBtnIconStop.hidden = !isActive;
    els.primaryBtnText.textContent = view.btnText;
    els.primaryToggleBtn.disabled = view.btnDisabled;

    if (snap.state === "error" && snap.last_error) {
      showError("Streaming could not start", snap.last_error);
    }

    // Viewer URLs
    const allUrls = [
      ...(snap.https_urls || []).map((url) => ({ url, tag: "HTTPS · Recommended for LG TV" })),
      ...(snap.http_urls || []).map((url) => ({ url, tag: "HTTP" })),
    ];
    const showLinks =
      (snap.state === "waiting_for_viewer" || snap.state === "streaming") && allUrls.length > 0;
    els.viewerLinksPanel.hidden = !showLinks;
    els.keyframeBtn.disabled = snap.state !== "streaming";

    const tok = snap.active_auth_token || "";
    els.pairingTokenRow.hidden = !(showLinks && tok);
    els.activePairingToken.textContent = tok;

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
        tag.className = "url-row-tag";
        tag.textContent = entry.tag;
        info.appendChild(link);
        info.appendChild(tag);

        const copyBtn = document.createElement("button");
        copyBtn.type = "button";
        copyBtn.className = "btn btn-secondary btn-sm";
        copyBtn.textContent = "Copy URL";
        copyBtn.addEventListener("click", async () => {
          try {
            await navigator.clipboard.writeText(entry.url);
            showToast(`Copied ${entry.url}`);
          } catch {
            showToast("Copy blocked by browser — select the URL text to copy.");
          }
        });

        row.appendChild(info);
        row.appendChild(copyBtn);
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
    const isStreaming = snap.state === "streaming";

    els.telemetryPanel.setAttribute("data-idle", isStreaming ? "false" : "true");
    els.telemetrySubtitle.textContent = isStreaming
      ? "Updated every second · Target glass-to-glass latency under 40 ms"
      : "Start streaming to view real-time latency";

    els.kpiCapture.textContent = fmtMs(t.capture_ms_p95);
    els.kpiEncode.textContent = fmtMs(t.encode_ms_p95);
    els.kpiPacketize.textContent = fmtMs(t.packetize_ms_p95);
    els.kpiBitrate.textContent =
      t.current_bitrate_kbps > 0 ? `${(t.current_bitrate_kbps / 1000).toFixed(1)} Mbps` : "—";
    els.kpiProfile.textContent = `Profile: ${t.profile_level_id || "—"}`;

    if (isStreaming) {
      setKpiTone(els.kpiCaptureCard, t.capture_ms_p95, 2.0);
      setKpiTone(els.kpiEncodeCard, t.encode_ms_p95, 6.0);
      setKpiTone(els.kpiPacketizeCard, t.packetize_ms_p95, 3.0);
      els.kpiZeroCopy.textContent = t.zero_copy_active ? "Zero-copy" : "SHM / CPU";
      els.kpiFrames.textContent = `Captured: ${t.video_frames_captured || 0}`;
      const drops = (t.video_frames_dropped || 0) + (t.video_packets_dropped || 0);
      els.kpiDrops.textContent = `${drops} / ${(t.rtcp_packet_loss_pct || 0).toFixed(1)}%`;
      els.kpiRtt.textContent = `RTT: ${t.rtcp_rtt_ms > 0 ? `${t.rtcp_rtt_ms.toFixed(1)} ms` : "—"}`;
      els.activeEncoderChip.className = "status-pill status-live";
      els.activeEncoderText.textContent = t.active_encoder || snap.mode_label || "Active";
    } else {
      setKpiTone(els.kpiCaptureCard, 0, 2.0);
      setKpiTone(els.kpiEncodeCard, 0, 6.0);
      setKpiTone(els.kpiPacketizeCard, 0, 3.0);
      els.kpiZeroCopy.textContent = "—";
      els.kpiFrames.textContent = "Frames: 0";
      els.kpiDrops.textContent = "—";
      els.kpiRtt.textContent = "RTT: —";
      els.activeEncoderChip.className = "status-pill status-neutral";
      els.activeEncoderText.textContent =
        snap.state === "waiting_for_viewer" ? "Waiting for viewer" : "Encoder idle";
    }
  }

  /* ---------------- Firewall Rendering ---------------- */
  function renderFirewall(fw) {
    lastFirewall = fw;

    if (fw.managed_active) {
      els.firewallBadge.className = "status-pill status-live";
      els.firewallStatusText.textContent = "Open (managed)";
    } else if (fw.backend === "ufw" && fw.available) {
      const warn = fw.needs_allow_non_lan && els.lanOnly.checked;
      els.firewallBadge.className = warn ? "status-pill status-warn" : "status-pill status-info";
      els.firewallStatusText.textContent = warn ? "Needs non-LAN opt-in" : "ufw ready";
    } else if (fw.platform === "windows" && fw.available) {
      els.firewallBadge.className = "status-pill status-info";
      els.firewallStatusText.textContent = "Windows Firewall (UAC ready)";
    } else if (fw.platform === "windows") {
      els.firewallBadge.className = "status-pill status-info";
      els.firewallStatusText.textContent = "Windows Firewall (manual)";
    } else {
      els.firewallBadge.className = "status-pill status-neutral";
      els.firewallStatusText.textContent = "Not managed";
    }

    els.firewallSubnets.innerHTML = "";
    const subnets = fw.subnets || [];
    if (subnets.length === 0) {
      const empty = document.createElement("span");
      empty.className = "text-muted";
      empty.textContent = "No active LAN subnet detected.";
      els.firewallSubnets.appendChild(empty);
    } else {
      for (const s of subnets) {
        const chip = document.createElement("span");
        chip.className = s.is_rfc1918 ? "status-pill status-neutral" : "status-pill status-warn";
        chip.textContent = `${s.cidr} · ${s.iface}`;
        els.firewallSubnets.appendChild(chip);
      }
    }

    if (fw.needs_allow_non_lan && els.lanOnly.checked) {
      const names = subnets
        .filter((s) => !s.is_rfc1918)
        .map((s) => s.cidr)
        .join(", ");
      els.firewallNonLanText.textContent =
        `Your active subnet (${names}) is outside 10.x / 172.16–31.x / 192.168.x. Turn off "Restrict to Home Network" (or confirm when opening firewall ports) so your TV can connect.`;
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

    els.firewallLinuxControls.hidden =
      !fw.available || (fw.platform !== "linux" && fw.platform !== "windows");
    els.openFirewallBtn.disabled = !fw.pkexec_available;
    els.closeFirewallBtn.disabled = !fw.pkexec_available;

    const cmd = fw.managed_active ? fw.manual_close_cmd : fw.manual_open_cmd;
    if (cmd && (fw.platform === "windows" || !fw.pkexec_available || fw.last_error)) {
      els.firewallManualCmd.textContent = cmd;
      els.firewallManualBox.hidden = false;
    } else {
      els.firewallManualBox.hidden = true;
    }

    updateOverviewSummary();
  }

  /* ---------------- Data Refreshers ---------------- */
  async function refreshStatus() {
    try {
      const snap = await apiGet("/api/status");
      renderStatus(snap);
    } catch {
      els.statusBadge.className = "status-pill status-error";
      els.statusText.textContent = "Disconnected";
      els.stateDescription.textContent =
        "Lost connection to the local GHostDMI daemon. Restart ghostdmi --ui and reload this page.";
    }
  }

  async function refreshDisplays() {
    try {
      const data = await apiGet("/api/displays");
      renderDisplays(data);
    } catch {
      const errHtml =
        '<div class="inline-callout callout-warn">Could not query displays. Make sure ghostdmi is running locally.</div>';
      els.displayContent.innerHTML = errHtml;
      els.quickCaptureContent.innerHTML = errHtml;
    }
  }

  async function refreshFirewall() {
    try {
      const fw = await apiGet("/api/firewall");
      renderFirewall(fw);
    } catch {
      els.firewallBadge.className = "status-pill status-neutral";
      els.firewallStatusText.textContent = "Unavailable";
    }
  }

  /* ---------------- Actions ---------------- */
  async function handleOpenFirewall() {
    let allowNonLan = !els.lanOnly.checked;
    if (lastFirewall?.needs_allow_non_lan && els.lanOnly.checked) {
      const ok = await confirmAction(
        "Allow non-RFC1918 local subnet?",
        "Your detected subnet is outside standard private home LAN ranges (10.x, 172.16–31.x, 192.168.x). Include it in the temporary firewall rule and turn off Restrict to Home Network?",
        "Include Subnet & Open"
      );
      if (!ok) return;
      allowNonLan = true;
      els.lanOnly.checked = false;
      els.nonLanWarning.hidden = false;
      const cfg = readConfigFromForm();
      await apiPost("/api/config", cfg);
      savedConfigSnapshot = cfg;
      updateDirtyState();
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
    if (!validateForm(cfg)) return;

    const { status, data } = await apiPost("/api/start", cfg);
    if (!data.ok) {
      const uiField = mapServerErrorField(data.error_field);
      setFieldError(uiField, data.message);
      revealField(uiField);
      showError("Could not start stream", data.message || `Server returned HTTP ${status}.`);
      return;
    }
    savedConfigSnapshot = cfg;
    updateDirtyState();
    showToast("Starting stream…");
    await refreshStatus();
  }

  async function handleSaveSettings(ev) {
    ev.preventDefault();
    clearError();
    const cfg = readConfigFromForm();
    if (!validateForm(cfg)) return;

    const { data } = await apiPost("/api/config", cfg);
    if (!data.ok) {
      const uiField = mapServerErrorField(data.error_field);
      setFieldError(uiField, data.message);
      revealField(uiField);
      showError("Settings were not applied", data.message || "Check highlighted fields.");
      return;
    }
    savedConfigSnapshot = cfg;
    updateDirtyState();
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

  /* ---------------- Event Wiring ---------------- */
  els.primaryToggleBtn.addEventListener("click", handleStartOrStop);
  els.settingsForm.addEventListener("submit", handleSaveSettings);
  els.dismissErrorBtn.addEventListener("click", clearError);

  els.discardDraftBtn.addEventListener("click", () => {
    if (!savedConfigSnapshot) return;
    applyConfigToForm(savedConfigSnapshot);
    clearFieldErrors();
    updateDirtyState();
    showToast("Unsaved changes discarded.");
  });

  const onRefreshDisplaysClick = async () => {
    await refreshDisplays();
    showToast("Display list refreshed.");
  };
  els.refreshDisplaysBtn.addEventListener("click", onRefreshDisplaysClick);
  els.overviewRefreshDisplaysBtn.addEventListener("click", onRefreshDisplaysClick);

  els.keyframeBtn.addEventListener("click", async () => {
    const { data } = await apiPost("/api/keyframe", {});
    showToast(data.ok ? "Keyframe requested." : data.message || "No active viewer.");
  });

  els.sourceLive.addEventListener("change", () => {
    updateSourceVisibility();
    updateDirtyState();
  });
  els.sourceSynthetic.addEventListener("change", () => {
    updateSourceVisibility();
    updateDirtyState();
  });

  els.audioEnabled.addEventListener("change", () => {
    updateAudioVisibility();
    updateDirtyState();
  });
  els.audioTarget.addEventListener("input", updateDirtyState);

  els.resPreset.addEventListener("change", () => {
    const v = els.resPreset.value;
    if (v !== "custom") {
      const [w, h] = v.split("x");
      els.width.value = w;
      els.height.value = h;
      setFieldError("width", "");
      setFieldError("height", "");
    }
    updateResolutionUI();
    updateDirtyState();
  });

  els.width.addEventListener("input", () => {
    setFieldError("width", "");
    updateResolutionUI();
    updateDirtyState();
  });
  els.height.addEventListener("input", () => {
    setFieldError("height", "");
    updateResolutionUI();
    updateDirtyState();
  });

  for (const radio of els.fpsRadios) {
    radio.addEventListener("change", () => {
      if (radio.value !== "custom") {
        els.fps.value = radio.value;
        setFieldError("fps", "");
      }
      updateFpsUI();
      updateDirtyState();
    });
  }
  els.fps.addEventListener("input", () => {
    setFieldError("fps", "");
    updateDirtyState();
  });

  els.bitrateRange.addEventListener("input", () => {
    els.bitrateNumber.value = els.bitrateRange.value;
    setFieldError("bitrateNumber", "");
    updateBitrateUI();
    updateDirtyState();
  });
  els.bitrateNumber.addEventListener("input", () => {
    const val = parseInt(els.bitrateNumber.value, 10);
    if (Number.isInteger(val)) {
      els.bitrateRange.value = Math.min(50000, Math.max(500, val));
    }
    setFieldError("bitrateNumber", "");
    updateBitrateUI();
    updateDirtyState();
  });
  for (const btn of els.bitratePresetBtns) {
    btn.addEventListener("click", () => {
      const val = btn.dataset.bitrate;
      els.bitrateNumber.value = val;
      els.bitrateRange.value = val;
      setFieldError("bitrateNumber", "");
      updateBitrateUI();
      updateDirtyState();
    });
  }

  els.profile.addEventListener("change", () => {
    updateEncodingSummaryMeta();
    updateDirtyState();
  });
  els.encoder.addEventListener("change", () => {
    updateEncodingSummaryMeta();
    updateDirtyState();
  });

  els.enableHttp.addEventListener("change", () => {
    els.httpPort.disabled = !els.enableHttp.checked;
    updateDirtyState();
  });
  els.enableTls.addEventListener("change", () => {
    els.httpsPort.disabled = !els.enableTls.checked;
    updateDirtyState();
  });
  els.lanOnly.addEventListener("change", () => {
    els.nonLanWarning.hidden = els.lanOnly.checked;
    if (lastFirewall) renderFirewall(lastFirewall);
    updateDirtyState();
  });

  els.requireAuth.addEventListener("change", () => {
    updateAuthVisibility();
    updateDirtyState();
  });
  els.authToken.addEventListener("input", updateDirtyState);
  els.allowTakeover.addEventListener("change", updateDirtyState);
  els.manageFirewall.addEventListener("change", updateDirtyState);

  els.openFirewallBtn.addEventListener("click", handleOpenFirewall);
  els.closeFirewallBtn.addEventListener("click", handleCloseFirewall);
  els.refreshFirewallBtn.addEventListener("click", async () => {
    await refreshFirewall();
    showToast("Network subnets refreshed.");
  });

  els.copyFirewallCmdBtn.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(els.firewallManualCmd.textContent || "");
      showToast("Copied firewall command.");
    } catch {
      showToast("Copy blocked by browser — select the command text to copy.");
    }
  });

  els.copyPairingTokenBtn.addEventListener("click", async () => {
    try {
      await navigator.clipboard.writeText(els.activePairingToken.textContent || "");
      showToast("Copied pairing token.");
    } catch {
      showToast("Copy blocked by browser — select the token text to copy.");
    }
  });

  for (const id of [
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
    const el = document.getElementById(id);
    if (!el) continue;
    el.addEventListener("change", updateDirtyState);
    if (el.tagName === "INPUT" && el.type !== "checkbox") {
      el.addEventListener("input", updateDirtyState);
    }
  }

  els.resetDefaultsBtn.addEventListener("click", async () => {
    const ok = await confirmAction(
      "Reset all settings to defaults?",
      "This replaces your current unsaved and form settings across all tabs with recommended defaults. Click Apply Settings afterward to persist.",
      "Reset Defaults"
    );
    if (!ok) return;
    const previous = readConfigFromForm();
    const target = {
      ...DEFAULT_CONFIG,
      web_dir: previous.web_dir || "web",
      synthetic: !(lastStatus?.features?.linux_capture || lastStatus?.features?.windows_capture),
    };
    applyConfigToForm(target);
    clearFieldErrors();
    updateDirtyState();
    showToast("Defaults restored.", () => {
      applyConfigToForm(previous);
      updateDirtyState();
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

  // Keyboard shortcuts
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
