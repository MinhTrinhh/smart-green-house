#pragma once
#include <Arduino.h>

const char PAGE[] PROGMEM = R"PAGE(
<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Greenhouse Edge</title>
  <style>
    :root { font: 16px system-ui, sans-serif; color: #17332a; background: #f4f7f3; }
    body { max-width: 840px; margin: 2.5rem auto; padding: 0 1rem; }
    h1 { margin-bottom: .25rem; } p { line-height: 1.5; }
    .muted { color: #5b7066; } .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(180px, 1fr)); gap: .8rem; }
    section, .tile { background: white; border: 1px solid #d9e3da; border-radius: 12px; padding: 1rem; margin: 1rem 0; }
    .value { font-size: 1.8rem; font-weight: 700; margin-top: .3rem; }
    button { font: inherit; border: 0; border-radius: 7px; padding: .65rem .9rem; background: #126345; color: white; cursor: pointer; margin: .25rem; }
    button:disabled { opacity: .45; cursor: not-allowed; }
    input { font: inherit; padding: .5rem; max-width: 5rem; }
    #message { min-height: 1.5rem; } .error { color: #a12020; }
    .tabs { display: flex; border-bottom: 1px solid #d9e3da; margin-top: 1.5rem; }
    .tabs button { margin: 0 0 -1px; border: 1px solid #d9e3da; border-bottom: 1px solid white; border-radius: 9px 9px 0 0; background: white; color: #17332a; font-weight: 700; }
    .device-panel { border: 1px solid #d9e3da; border-top: 0; border-radius: 0 0 12px 12px; background: #fff; padding: 1rem; }
    .device-panel .tile { background: #f8faf7; }
    .manual-controls { margin-top: 1rem; transition: opacity .2s, filter .2s; }
    .manual-controls.inactive { opacity: .6; filter: blur(1px); }
    .manual-controls button:first-child { margin-left: 0; }
    .switch { display: inline-flex; align-items: center; gap: .65rem; background: transparent; color: inherit; padding: .4rem 0; margin: .25rem 1rem .25rem 0; }
    .switch:disabled { opacity: .55; }
    .switch-track { width: 2.8rem; height: 1.55rem; border-radius: 1rem; background: #a6b4aa; padding: .18rem; box-sizing: border-box; transition: background .2s; }
    .switch-thumb { display: block; width: 1.19rem; height: 1.19rem; border-radius: 50%; background: white; box-shadow: 0 1px 3px #0003; transition: transform .2s; }
    .switch[aria-checked="true"] .switch-track { background: #126345; }
    .switch[aria-checked="true"] .switch-thumb { transform: translateX(1.25rem); }
    .switch:focus-visible { outline: 2px solid #126345; outline-offset: 3px; }
  </style>
</head>
<body>
  <h1>Greenhouse Edge</h1>
  <div class="tabs" role="tablist" aria-label="Devices">
    <button id="device-tab" type="button" role="tab" aria-selected="true" aria-controls="device-panel">GreenHouse_1</button>
  </div>
  <main id="device-panel" class="device-panel" role="tabpanel" aria-labelledby="device-tab">
    <p class="muted">ESP32-S3 local page · <span id="link">Connecting…</span></p>

    <div class="grid">
      <div class="tile">Temperature <div class="value" id="temperature">—</div></div>
      <div class="tile">Humidity <div class="value" id="humidity">—</div></div>
      <div class="tile">Fan <div class="value" id="fan">—</div></div>
      <div class="tile">Vent <div class="value" id="vent">—</div></div>
    </div>
    <p>Last updated: <span id="updated">—</span></p>
    <p id="sensor-warning" class="error" hidden>Sensor error: temperature and humidity are last known readings.</p>

    <section>
      <h2>Control</h2>
      <p class="muted">Local manual controls. Cloud automatic control is available through Core IoT when the gateway has internet access. The DevKit confirms each command.</p>
      <div class="manual-controls">
        <button id="fan-toggle" class="switch" type="button" role="switch" aria-checked="false" aria-label="Fan" onclick="toggleFan()" disabled>
          <span>Fan: <strong id="fan-setting">Off</strong></span><span class="switch-track" aria-hidden="true"><span class="switch-thumb"></span></span>
        </button>
        <label>Vent angle <input id="angle" type="number" min="0" max="90" value="45" disabled>°</label>
        <button id="vent-button" type="button" onclick="setVent()" disabled>Set vent</button>
      </div>
      <p id="message" role="status"></p>
    </section>
  </main>
  <script>
    const $ = id => document.getElementById(id);
    let latestState = null;
    let deviceOnline = false;
    let commandPending = false;

    function renderControls() {
      const available = deviceOnline && !commandPending && latestState !== null;
      $('fan-setting').textContent = latestState?.fan_on ? 'On' : 'Off';
      $('fan-toggle').setAttribute('aria-checked', String(latestState?.fan_on === true));
      $('fan-toggle').disabled = !available;
      $('angle').disabled = !available;
      $('vent-button').disabled = !available;
    }

    function showState(s) {
      latestState = s;
      $('temperature').textContent = `${s.temperature_c.toFixed(1)} °C`;
      $('humidity').textContent = `${s.humidity_pct.toFixed(1)} %`;
      $('fan').textContent = s.fan_on ? 'On' : 'Off';
      $('vent').textContent = `${s.vent_angle}°`;
      $('updated').textContent = new Date().toLocaleTimeString();
      $('sensor-warning').hidden = s.sensor_ok !== false;
      renderControls();
    }

    async function refresh() {
      try {
        const r = await fetch('/api/state', { cache: 'no-store' });
        if (!r.ok) {
          let detail = 'DevKit offline or state stale';
          try { const err = await r.json(); if (err.detail) detail = err.detail; } catch (_) {}
          throw new Error(detail);
        }
        const s = await r.json();
        deviceOnline = true;
        $('link').textContent = 'DevKit connected';
        showState(s);
      } catch (e) {
        deviceOnline = false;
        $('link').textContent = e.message || 'DevKit offline or state stale';
        renderControls();
      }
    }

    async function send(method, params) {
      if (commandPending || !deviceOnline || !latestState) return;
      commandPending = true;
      $('message').textContent = 'Waiting for DevKit ACK…';
      renderControls();
      try {
        const r = await fetch('/api/commands', {
          method: 'POST',
          headers: { 'Content-Type': 'application/json' },
          body: JSON.stringify({ method, params })
        });
        const data = await r.json();
        if (!r.ok) throw new Error(data.detail || 'Command failed');
        $('message').textContent = 'DevKit confirmed the applied setting.';
        if (data.state) showState(data.state);
      } catch (e) {
        $('message').textContent = `Command failed: ${e.message}`;
      } finally {
        await refresh();
        commandPending = false;
        renderControls();
      }
    }

    function toggleFan() {
      if (latestState) send('setFan', { on: !latestState.fan_on });
    }

    function setVent() {
      if (!latestState) return;
      const angle = Number($('angle').value);
      if (!Number.isInteger(angle) || angle < 0 || angle > 90) {
        $('message').textContent = 'Enter a whole angle from 0 to 90.';
        return;
      }
      send('setVent', { angle });
    }

    refresh();
    setInterval(() => { if (!commandPending) refresh(); }, 2000);
  </script>
</body>
</html>
)PAGE";
