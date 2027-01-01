//////////////////////////////////////////
//                                      //
//        ESP32-S3 WROOM - SERVEUR      //
//      PAGE WEB LOCALE (HTML)          //
//                                      //
//////////////////////////////////////////
//
// Page servie par l'ESP sur le réseau de la maison (http://teloiray.local).
// Elle reste utilisable même si Internet est coupé.
// Le tableau de bord à distance (Serveur/dashboard) a la même présentation.

#pragma once

#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="fr">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>TeloIray - Maison</title>
<style>
  :root { color-scheme: light dark; --on: #f9c74f; --warn: #c62828; }
  * { box-sizing: border-box; }
  body { margin: 0; font-family: system-ui, sans-serif; background: Canvas; color: CanvasText; }
  main { max-width: 640px; margin: 0 auto; padding: 24px 16px; }
  h1 { font-size: 1.4rem; margin: 0 0 4px; }
  h2 { font-size: 1rem; margin: 24px 0 10px; opacity: .8; }
  .sub { opacity: .7; margin: 0 0 8px; font-size: .9rem; }
  .grid { display: grid; grid-template-columns: repeat(auto-fill, minmax(140px, 1fr)); gap: 10px; }
  .lamp { display: flex; flex-direction: column; align-items: flex-start; gap: 4px; padding: 14px;
          border: 1px solid #8884; border-radius: 12px; background: #8881; color: inherit;
          font: inherit; text-align: left; cursor: pointer; }
  .lamp .icon { font-size: 1.4rem; filter: grayscale(1); opacity: .5; }
  .lamp .name { font-weight: 600; }
  .lamp .state { font-size: .8rem; opacity: .75; }
  .lamp.on { background: var(--on); color: #222; border-color: var(--on); }
  .lamp.on .icon { filter: none; opacity: 1; }
  .lamp.pending { opacity: .5; }
  .alarm { border: 1px solid #8884; border-radius: 12px; padding: 10px 16px; }
  .alarm.triggered { border-color: var(--warn); background: #c628281f; }
  .alarm .banner { color: var(--warn); font-weight: 700; padding: 6px 0; }
  .alarm .note { opacity: .75; font-size: .85rem; padding: 6px 0; }
  .zone { display: flex; justify-content: space-between; align-items: center; padding: 6px 0; gap: 12px; }
  .zone.sub { padding-left: 20px; }
  .zone button { padding: 8px 14px; border-radius: 8px; border: 1px solid #8886; background: #8882;
                 color: inherit; font: inherit; cursor: pointer; }
  .zone button:disabled { opacity: .4; cursor: default; }
  details { margin-top: 24px; border: 1px solid #8884; border-radius: 12px; padding: 12px 16px; }
  summary { cursor: pointer; opacity: .8; }
  .row { display: flex; justify-content: space-between; padding: 4px 0; }
  .row span:first-child { opacity: .7; }
  #err { color: var(--warn); min-height: 1.2em; margin-top: 12px; }
</style>
</head>
<body>
<main>
  <h1>TeloIray Intelligente Home</h1>
  <p class="sub">Réseau local</p>

  <div id="alarm"></div>
  <div id="lights"></div>

  <details>
    <summary>Informations ESP32</summary>
    <div class="row"><span>Adresse IP</span><span id="ip">-</span></div>
    <div class="row"><span>Mode</span><span id="mode">-</span></div>
    <div class="row"><span>Cloud</span><span id="cloud">-</span></div>
    <div class="row"><span>Signal WiFi</span><span id="rssi">-</span></div>
    <div class="row"><span>Mémoire libre</span><span id="heap">-</span></div>
    <div class="row"><span>Allumé depuis</span><span id="uptime">-</span></div>
  </details>

  <div id="err"></div>
</main>

<script>
const FLOORS = { rdc: 'Rez-de-chaussée', etage: '1er étage' };
const $ = id => document.getElementById(id);

function fmtUptime(s) {
  const j = Math.floor(s / 86400), h = Math.floor(s % 86400 / 3600),
        m = Math.floor(s % 3600 / 60);
  return (j ? j + 'j ' : '') + h + 'h ' + m + 'min';
}

function el(tag, cls, text) {
  const e = document.createElement(tag);
  if (cls) e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

// Une tuile par lampe, regroupées par étage.
function renderLights(lights) {
  const root = $('lights');
  root.replaceChildren();
  for (const floor of Object.keys(FLOORS)) {
    const list = lights.filter(l => l.floor === floor);
    if (!list.length) continue;
    root.append(el('h2', '', FLOORS[floor]));
    const grid = el('div', 'grid');
    for (const l of list) {
      const btn = el('button', 'lamp' + (l.on === true ? ' on' : ''));
      btn.append(el('span', 'icon', '💡'), el('span', 'name', l.name),
                 el('span', 'state', l.on === true ? 'Allumée' : l.on === false ? 'Éteinte' : 'Toucher pour basculer'));
      btn.onclick = () => toggle(l.id, btn);
      grid.append(btn);
    }
    root.append(grid);
  }
}

// Section alarme (Arduino Uno) : état des deux zones + armer / désarmer.
function renderAlarm(a) {
  const root = $('alarm');
  root.replaceChildren();
  if (!a) return;
  root.append(el('h2', '', 'Alarme'));
  const box = el('div', 'alarm' + (a.triggered ? ' triggered' : ''));
  if (!a.link) box.append(el('div', 'note', 'Arduino Uno injoignable : vérifier la liaison RS485.'));
  if (a.triggered) box.append(el('div', 'banner', '⚠ ALARME DÉCLENCHÉE'));
  // Intérieure = RDC (A0) + étage (A1), armés ensemble ou séparément.
  const zones = [
    { id: 'in', label: 'Intérieure', name: "l'alarme intérieure (RDC + étage)" },
    { id: 'rdc', label: 'RDC', name: "l'alarme du RDC", sub: true },
    { id: 'etage', label: 'Étage', name: "l'alarme de l'étage", sub: true },
    { id: 'out', label: 'Extérieure', name: "l'alarme extérieure" },
  ];
  for (const z of zones) {
    const armed = z.id === 'in' ? a.rdc && a.etage : a[z.id];
    const partial = z.id === 'in' && !armed && (a.rdc || a.etage);
    const row = el('div', 'zone' + (z.sub ? ' sub' : ''));
    const text = el('span', '', z.label + ' : ');
    text.append(el('b', '', a.link ? (armed ? 'armée' : partial ? 'partielle' : 'désarmée') : '?'));
    const btn = el('button', '', armed ? 'Désarmer' : 'Armer');
    btn.disabled = !(a.link);
    btn.onclick = () => {
      if (confirm((armed ? 'Désarmer ' : 'Armer ') + z.name + ' ?'))
        setAlarm(z.id, armed ? 'off' : 'on', btn);
    };
    row.append(text, btn);
    box.append(row);
  }
  root.append(box);
}

function render(d) {
  renderAlarm(d.alarm);
  renderLights(d.lights || []);
  $('ip').textContent = d.ip;
  $('mode').textContent = d.mode === 'ap' ? "Point d'accès" : 'WiFi';
  $('cloud').textContent = d.cloud ? 'connecté' : 'non connecté';
  $('rssi').textContent = d.mode === 'ap' ? '-' : d.rssi + ' dBm';
  $('heap').textContent = Math.round(d.heap / 1024) + ' Ko';
  $('uptime').textContent = fmtUptime(d.uptime);
  $('err').textContent = '';
}

function fail() { $('err').textContent = 'ESP32 injoignable'; }

function refresh() {
  fetch('/api/status').then(r => r.json()).then(render).catch(fail);
}

function toggle(id, btn) {
  btn.classList.add('pending');
  fetch('/api/light', { method: 'POST', body: new URLSearchParams({ id, state: 'toggle' }) })
    .then(r => r.json()).then(refresh).catch(fail);
}

function setAlarm(id, state, btn) {
  btn.disabled = true;
  fetch('/api/alarm', { method: 'POST', body: new URLSearchParams({ id, state }) })
    .then(r => r.json())
    .then(d => { if (d.error) $('err').textContent = d.error; setTimeout(refresh, 500); })
    .catch(fail);
}

refresh();
setInterval(refresh, 2000);
</script>
</body>
</html>
)rawliteral";
