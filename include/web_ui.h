#pragma once

#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>AquaSonic – Cistern</title>
  <style>
    :root {
      --bg: #0b1220;
      --card: #131d31;
      --card-inner: #0e1729;
      --border: #22304d;
      --text: #e6eefb;
      --muted: #8ea0c0;
      --accent: #38bdf8;
      --accent-dark: #0284c7;
      --ok: #34d399;
      --warn: #f59e0b;
      --err: #f87171;
    }
    * { box-sizing: border-box; }
    body {
      margin: 0;
      min-height: 100vh;
      font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
      background: radial-gradient(circle at top, #13223d 0%, var(--bg) 55%);
      color: var(--text);
      display: flex;
      justify-content: center;
      padding: 24px 16px 36px;
    }
    .wrap {
      width: 100%;
      max-width: 500px;
      display: flex;
      flex-direction: column;
      gap: 16px;
    }
    header {
      display: flex;
      align-items: center;
      justify-content: space-between;
    }
    .brand {
      font-size: 1.25rem;
      font-weight: 700;
      letter-spacing: 0.2px;
    }
    .brand span {
      color: var(--muted);
      font-weight: 400;
      font-size: 0.95rem;
      margin-left: 6px;
    }
    .badge {
      display: inline-flex;
      align-items: center;
      gap: 6px;
      padding: 5px 10px;
      border-radius: 999px;
      font-size: 0.78rem;
      font-weight: 600;
      background: var(--card);
      border: 1px solid var(--border);
      color: var(--muted);
    }
    .dot {
      width: 8px;
      height: 8px;
      border-radius: 50%;
      background: var(--muted);
    }
    .badge.ok .dot { background: var(--ok); box-shadow: 0 0 8px var(--ok); }
    .badge.ok { color: var(--ok); }
    .badge.warn .dot { background: var(--warn); }
    .badge.warn { color: var(--warn); }
    .badge.err .dot { background: var(--err); }
    .badge.err { color: var(--err); }

    .card {
      background: var(--card);
      border: 1px solid var(--border);
      border-radius: 16px;
      padding: 20px;
      box-shadow: 0 12px 30px rgba(0, 0, 0, 0.25);
    }
    .hero {
      display: flex;
      align-items: center;
      gap: 20px;
    }
    .tank {
      position: relative;
      width: 84px;
      height: 132px;
      flex-shrink: 0;
      border-radius: 12px;
      background: #0a1222;
      border: 2px solid #2d4269;
      overflow: hidden;
    }
    .tank-water {
      position: absolute;
      left: 0;
      right: 0;
      bottom: 0;
      height: 0%;
      background: linear-gradient(180deg, #38bdf8 0%, #0284c7 65%, #0369a1 100%);
      transition: height 0.5s ease;
    }
    .tank-water::before {
      content: "";
      position: absolute;
      top: 0;
      left: 0;
      right: 0;
      height: 3px;
      background: rgba(186, 230, 253, 0.85);
    }
    .tank-marks {
      position: absolute;
      inset: 0;
      display: flex;
      flex-direction: column;
      justify-content: space-between;
      padding: 8px 0;
      pointer-events: none;
    }
    .tank-marks span {
      display: block;
      width: 14px;
      height: 1px;
      background: rgba(230, 238, 251, 0.25);
    }
    .hero-info {
      flex: 1;
      min-width: 0;
    }
    .label {
      color: var(--muted);
      font-size: 0.78rem;
      text-transform: uppercase;
      letter-spacing: 0.9px;
    }
    .value {
      margin: 4px 0 2px;
      font-size: 3.1rem;
      font-weight: 700;
      font-variant-numeric: tabular-nums;
      line-height: 1.05;
    }
    .unit {
      font-size: 1.4rem;
      color: var(--accent);
      font-weight: 600;
      margin-left: 3px;
    }
    .liters {
      font-size: 1.02rem;
      font-weight: 600;
      color: #bae6fd;
      margin-bottom: 4px;
    }
    .sub {
      color: var(--muted);
      font-size: 0.86rem;
      line-height: 1.4;
    }
    .section-head {
      display: flex;
      justify-content: space-between;
      align-items: center;
      margin-bottom: 12px;
      font-size: 0.88rem;
      font-weight: 600;
      color: var(--text);
    }
    .section-head .meta {
      font-weight: 400;
      font-size: 0.8rem;
      color: var(--muted);
    }
    svg {
      width: 100%;
      height: 110px;
      display: block;
    }
    .form-grid {
      display: flex;
      flex-direction: column;
      gap: 12px;
    }
    .field label {
      display: block;
      font-size: 0.8rem;
      color: var(--muted);
      margin-bottom: 5px;
    }
    .input-row {
      display: flex;
      gap: 8px;
    }
    input[type="number"] {
      flex: 1;
      min-width: 0;
      padding: 10px 12px;
      border-radius: 10px;
      border: 1px solid var(--border);
      background: var(--card-inner);
      color: var(--text);
      font-size: 0.96rem;
      font-variant-numeric: tabular-nums;
      outline: none;
    }
    input[type="number"]:focus {
      border-color: var(--accent);
    }
    button {
      border: 1px solid var(--border);
      border-radius: 10px;
      padding: 10px 13px;
      font-size: 0.85rem;
      font-weight: 600;
      cursor: pointer;
      color: var(--text);
      background: #1b2a47;
      transition: background 0.15s ease, border-color 0.15s ease;
    }
    button:hover {
      background: #24375c;
      border-color: #35507f;
    }
    button.primary {
      background: var(--accent-dark);
      border-color: var(--accent);
      color: #fff;
      width: 100%;
      padding: 11px;
      font-size: 0.92rem;
    }
    button.primary:hover {
      background: #0369a1;
    }
    .hint {
      font-size: 0.78rem;
      color: var(--muted);
      line-height: 1.4;
      margin: 0;
    }
    .msg {
      font-size: 0.82rem;
      min-height: 1.2em;
      text-align: center;
    }
    .msg.ok { color: var(--ok); }
    .msg.err { color: var(--err); }
    .grid {
      display: grid;
      grid-template-columns: repeat(2, 1fr);
      gap: 10px;
    }
    .stat {
      background: var(--card-inner);
      border: 1px solid var(--border);
      border-radius: 12px;
      padding: 12px 8px;
      text-align: center;
    }
    .stat-k {
      font-size: 0.7rem;
      color: var(--muted);
      text-transform: uppercase;
      letter-spacing: 0.5px;
    }
    .stat-v {
      margin-top: 4px;
      font-size: 0.88rem;
      font-weight: 600;
      font-variant-numeric: tabular-nums;
      overflow: hidden;
      text-overflow: ellipsis;
    }
    footer {
      text-align: center;
      font-size: 0.76rem;
      color: var(--muted);
    }
    footer a { color: var(--accent); text-decoration: none; }
    @media (max-width: 380px) {
      .hero { flex-direction: column; text-align: center; }
    }
  </style>
</head>
<body>
  <main class="wrap">
    <header>
      <div class="brand">AquaSonic<span>Cistern</span></div>
      <div id="statusBadge" class="badge"><span class="dot"></span><span id="statusText">Connecting…</span></div>
    </header>

    <section class="card hero">
      <div class="tank" aria-label="Fill level gauge">
        <div id="tankWater" class="tank-water"></div>
        <div class="tank-marks"><span></span><span></span><span></span><span></span><span></span></div>
      </div>
      <div class="hero-info">
        <div class="label">Fill Level</div>
        <div class="value"><span id="fillPct">--</span><span class="unit">%</span></div>
        <div id="litersLine" class="liters" style="display:none;"></div>
        <div id="distSub" class="sub">Waiting for reading…</div>
        <div id="rangeSub" class="sub" style="margin-top:4px;">Range: --</div>
      </div>
    </section>

    <section class="card">
      <div class="section-head">
        <span>Fill Level History</span>
        <span id="chartRange" class="meta">—</span>
      </div>
      <svg id="chart" viewBox="0 0 360 110" preserveAspectRatio="none">
        <polyline id="chartArea" fill="rgba(56,189,248,0.14)" stroke="none" points=""></polyline>
        <polyline id="chartLine" fill="none" stroke="#38bdf8" stroke-width="2.2" stroke-linejoin="round" stroke-linecap="round" points=""></polyline>
      </svg>
    </section>

    <section class="card">
      <div class="section-head">
        <span>Calibration</span>
        <span class="meta">stored in flash</span>
      </div>
      <form id="cfgForm" class="form-grid">
        <div class="field">
          <label for="minDist">Minimum distance – 100% full (cm)</label>
          <div class="input-row">
            <input id="minDist" type="number" step="0.1" min="0" max="600" required>
            <button type="button" id="useCurMin" title="Use current distance">Current</button>
          </div>
        </div>
        <div class="field">
          <label for="maxDist">Maximum distance – 0% empty (cm)</label>
          <div class="input-row">
            <input id="maxDist" type="number" step="0.1" min="1" max="600" required>
            <button type="button" id="useCurMax" title="Use current distance">Current</button>
          </div>
        </div>
        <div class="field">
          <label for="capLiters">Capacity in liters (optional, 0 = off)</label>
          <div class="input-row">
            <input id="capLiters" type="number" step="1" min="0" max="1000000" required>
          </div>
        </div>
        <p class="hint">Tip: The AJ-SR04M has a blind zone of roughly 20–25 cm. Keep enough clearance above the water at 100% full.</p>
        <button type="submit" class="primary">Save</button>
        <div id="cfgMsg" class="msg"></div>
      </form>
    </section>

    <section class="grid">
      <div class="stat">
        <div class="stat-k">Wi-Fi</div>
        <div id="rssi" class="stat-v">-- dBm</div>
      </div>
      <div class="stat">
        <div class="stat-k">Uptime</div>
        <div id="uptime" class="stat-v">--</div>
      </div>
      <div class="stat">
        <div class="stat-k">IP</div>
        <div id="ipAddr" class="stat-v">--</div>
      </div>
      <div class="stat">
        <div class="stat-k">MQTT</div>
        <div id="mqttState" class="stat-v">--</div>
      </div>
    </section>

    <footer>
      API: <a href="/api/distance">/api/distance</a> · <a href="/api/config">/api/config</a>
    </footer>
  </main>

  <script>
    const MAX_POINTS = 40;
    const history = [];
    let currentDist = null;
    const el = (id) => document.getElementById(id);

    function setBadge(kind, text) {
      el("statusBadge").className = "badge " + kind;
      el("statusText").textContent = text;
    }

    function setCfgMsg(kind, text) {
      const msgEl = el("cfgMsg");
      msgEl.className = "msg " + kind;
      msgEl.textContent = text;
    }

    function formatUptime(sec) {
      const h = Math.floor(sec / 3600);
      const m = Math.floor((sec % 3600) / 60);
      const s = sec % 60;
      if (h > 0) return `${h}h ${m}m`;
      if (m > 0) return `${m}m ${s}s`;
      return `${s}s`;
    }

    function drawChart() {
      const line = el("chartLine");
      const area = el("chartArea");
      const range = el("chartRange");
      if (history.length < 2) {
        line.setAttribute("points", "");
        area.setAttribute("points", "");
        range.textContent = "—";
        return;
      }
      let min = Math.min(...history);
      let max = Math.max(...history);
      range.textContent = `${min.toFixed(0)} – ${max.toFixed(0)} %`;
      if (max - min < 4) {
        min = Math.max(0, min - 2);
        max = Math.min(100, max + 2);
      }
      const width = 360, height = 100, pad = 5;
      const pts = history.map((v, i) => {
        const x = (i / (MAX_POINTS - 1)) * width;
        const y = pad + (1 - (v - min) / (max - min)) * (height - pad * 2);
        return `${x.toFixed(1)},${y.toFixed(1)}`;
      });
      const lastX = ((history.length - 1) / (MAX_POINTS - 1)) * width;
      line.setAttribute("points", pts.join(" "));
      area.setAttribute("points", `0,${height} ${pts.join(" ")} ${lastX.toFixed(1)},${height}`);
    }

    async function loadConfig() {
      try {
        const res = await fetch("/api/config", { cache: "no-store" });
        if (!res.ok) return;
        const cfg = await res.json();
        el("minDist").value = Number(cfg.min_dist_cm).toFixed(1);
        el("maxDist").value = Number(cfg.max_dist_cm).toFixed(1);
        el("capLiters").value = Math.round(Number(cfg.capacity_liters));
      } catch (_) {}
    }

    async function poll() {
      try {
        const res = await fetch("/api/distance", { cache: "no-store" });
        if (!res.ok) throw new Error("HTTP " + res.status);
        const data = await res.json();

        el("rssi").textContent = `${data.rssi} dBm`;
        el("uptime").textContent = formatUptime(data.uptime_s);
        el("ipAddr").textContent = data.ip || "--";
        const mqttMap = { connected: "Connected", disconnected: "Disconnected", disabled: "Disabled" };
        el("mqttState").textContent = mqttMap[data.mqtt] || "--";
        el("rangeSub").textContent = `100%: ${data.min_dist_cm.toFixed(1)} cm · 0%: ${data.max_dist_cm.toFixed(1)} cm`;

        if (data.valid && typeof data.distance_cm === "number") {
          currentDist = data.distance_cm;
          const pct = Math.max(0, Math.min(100, data.fill_percent));
          el("fillPct").textContent = pct.toFixed(pct >= 99.95 || pct <= 0.05 ? 0 : 1);
          el("tankWater").style.height = `${pct.toFixed(1)}%`;

          if (data.capacity_liters > 0 && typeof data.liters === "number") {
            el("litersLine").style.display = "block";
            el("litersLine").textContent = `${Math.round(data.liters).toLocaleString("en-US")} L / ${Math.round(data.capacity_liters).toLocaleString("en-US")} L`;
          } else {
            el("litersLine").style.display = "none";
          }

          el("distSub").textContent = `Distance: ${data.distance_cm.toFixed(1)} cm (${(data.distance_cm / 100).toFixed(2)} m) · ${new Date().toLocaleTimeString()}`;

          if (data.distance_cm < data.min_dist_cm) {
            setBadge("warn", "Full / Overflow");
          } else {
            setBadge("ok", "Live");
          }

          history.push(pct);
          if (history.length > MAX_POINTS) history.shift();
          drawChart();
        } else {
          currentDist = null;
          el("fillPct").textContent = "--";
          el("tankWater").style.height = "0%";
          el("litersLine").style.display = "none";
          el("distSub").textContent = "No echo (too close < 20 cm or out of range)";
          setBadge("warn", "No Echo");
        }
      } catch (_) {
        setBadge("err", "Offline");
        el("distSub").textContent = "Cannot connect to ESP8266";
      }
    }

    el("useCurMin").addEventListener("click", () => {
      if (currentDist === null) {
        setCfgMsg("err", "No valid reading available.");
        return;
      }
      el("minDist").value = currentDist.toFixed(1);
      setCfgMsg("ok", `Current value (${currentDist.toFixed(1)} cm) filled in – click Save to apply.`);
    });

    el("useCurMax").addEventListener("click", () => {
      if (currentDist === null) {
        setCfgMsg("err", "No valid reading available.");
        return;
      }
      el("maxDist").value = currentDist.toFixed(1);
      setCfgMsg("ok", `Current value (${currentDist.toFixed(1)} cm) filled in – click Save to apply.`);
    });

    el("cfgForm").addEventListener("submit", async (e) => {
      e.preventDefault();
      setCfgMsg("", "Saving…");
      const body = new URLSearchParams({
        min_dist_cm: el("minDist").value,
        max_dist_cm: el("maxDist").value,
        capacity_liters: el("capLiters").value
      });
      try {
        const res = await fetch("/api/config", {
          method: "POST",
          headers: { "Content-Type": "application/x-www-form-urlencoded" },
          body
        });
        const data = await res.json();
        if (!res.ok || !data.ok) {
          setCfgMsg("err", data.error || "Failed to save calibration.");
          return;
        }
        el("minDist").value = Number(data.min_dist_cm).toFixed(1);
        el("maxDist").value = Number(data.max_dist_cm).toFixed(1);
        el("capLiters").value = Math.round(Number(data.capacity_liters));
        setCfgMsg("ok", "Saved!");
        poll();
      } catch (_) {
        setCfgMsg("err", "Connection error while saving.");
      }
    });

    loadConfig();
    poll();
    setInterval(poll, 1000);
  </script>
</body>
</html>
)rawliteral";
