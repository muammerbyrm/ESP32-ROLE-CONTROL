#pragma once

#include <pgmspace.h>

namespace relay {
namespace web {

// Stored directly in Flash (PROGMEM) to avoid heap String allocations per request.
static const char kWebUiHtml[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Relay Controller</title>
<style>
  *{box-sizing:border-box;margin:0;padding:0}
  body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:#141622;color:#f0f2f8;min-height:100vh;display:flex;flex-direction:column;align-items:center;padding:28px 16px}
  h1{font-size:1.45rem;font-weight:600;margin-bottom:6px}
  .sub{font-size:.82rem;opacity:.65;margin-bottom:20px}
  .controls{display:flex;gap:10px;align-items:center;margin-bottom:20px;font-size:.85rem}
  input[type=number]{width:92px;padding:6px 8px;border-radius:8px;border:1px solid #323750;background:#1d2033;color:#fff;text-align:center}
  .grid{display:grid;grid-template-columns:1fr 1fr;gap:14px;width:100%;max-width:440px}
  .card{background:#1d2033;border:1px solid #2d324c;border-radius:14px;padding:18px 12px;text-align:center}
  .card.active{border-color:#22c55e;box-shadow:0 0 12px rgba(34,197,94,.25)}
  .card h3{font-size:.95rem;margin-bottom:6px}
  .meta{font-size:.75rem;opacity:.65;margin-bottom:12px}
  button{width:100%;padding:13px 0;border:none;border-radius:10px;background:#5b5ce6;color:#fff;font-size:.95rem;font-weight:600;cursor:pointer}
  button:active{transform:scale(.97)}
  .stop{max-width:440px;margin-top:16px;background:#dc2626}
  .status{margin-top:16px;font-size:.8rem;opacity:.7;font-family:monospace}
</style>
</head>
<body>
  <h1>ESP32 Relay Controller</h1>
  <div class="sub">FreeRTOS Non-Blocking Momentary Pulse Controller</div>
  <div class="controls">
    <label for="pulse">Pulse (ms):</label>
    <input id="pulse" type="number" min="50" max="10000" step="50" value="500">
  </div>
  <div class="grid">
    <div class="card" id="c1"><h3>Relay 1</h3><div class="meta" id="m1">IDLE · 0x</div><button onclick="trig(1)">TRIGGER</button></div>
    <div class="card" id="c2"><h3>Relay 2</h3><div class="meta" id="m2">IDLE · 0x</div><button onclick="trig(2)">TRIGGER</button></div>
    <div class="card" id="c3"><h3>Relay 3</h3><div class="meta" id="m3">IDLE · 0x</div><button onclick="trig(3)">TRIGGER</button></div>
    <div class="card" id="c4"><h3>Relay 4</h3><div class="meta" id="m4">IDLE · 0x</div><button onclick="trig(4)">TRIGGER</button></div>
  </div>
  <button class="stop" onclick="stopAll()">EMERGENCY STOP ALL</button>
  <div class="status" id="status">Ready</div>
<script>
  const st = document.getElementById('status');
  async function refresh() {
    try {
      const r = await fetch('/api/status');
      const d = await r.json();
      d.channels.forEach(ch => {
        document.getElementById('c' + ch.id).classList.toggle('active', ch.active);
        document.getElementById('m' + ch.id).textContent = (ch.active ? 'ACTIVE' : 'IDLE') + ' · ' + ch.triggers + 'x';
      });
    } catch (_) {}
  }
  async function trig(id) {
    const ms = parseInt(document.getElementById('pulse').value, 10) || 500;
    st.textContent = 'Triggering relay ' + id + ' (' + ms + ' ms)...';
    try {
      const r = await fetch('/api/relay/' + id + '?ms=' + ms, { method: 'POST' });
      const d = await r.json();
      st.textContent = 'Relay ' + id + ': ' + d.status;
      refresh();
      setTimeout(refresh, ms + 80);
    } catch (_) {
      st.textContent = 'Connection error';
    }
  }
  async function stopAll() {
    try {
      await fetch('/api/stop', { method: 'POST' });
      st.textContent = 'All relays stopped';
      refresh();
    } catch (_) {
      st.textContent = 'Stop request failed';
    }
  }
  refresh();
  setInterval(refresh, 1500);
</script>
</body>
</html>
)rawliteral";

}  // namespace web
}  // namespace relay
