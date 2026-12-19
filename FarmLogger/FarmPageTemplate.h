#pragma once

#include <array>
#include <string_view>

inline constexpr std::array<std::string_view, 3> FARM_PAGE_TEMPLATE = {
R"TPL(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Farm drops</title>
<style>
:root {
  color-scheme: light;
  --bg: #f6f5f2; --panel: #ffffff; --fg: #191919; --muted: #666666; --line: #e3e1dc; --axis: #b9b6af;
  --ground: #8f8b83; --portal: #f47230;
  --white: #a8a49c; --blue: #257de0; --purple: #8e4fd6; --gold: #c98a00;
}
@media (prefers-color-scheme: dark) {
  :root {
    color-scheme: dark;
    --bg: #141414; --panel: #1f1f1f; --fg: #efefef; --muted: #9c9c9c; --line: #333333; --axis: #555555;
    --ground: #8a867e; --portal: #e76624;
    --white: #77746e; --blue: #338ced; --purple: #a873e8; --gold: #e0a514;
  }
}
* { box-sizing: border-box; }
[hidden] { display: none !important; }
body { margin: 0; background: var(--bg); color: var(--fg); font: 15px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif; }
main { max-width: 1000px; margin: 0 auto; padding: 24px 16px 40px; display: flex; flex-direction: column; gap: 20px; }
h1 { font: 400 30px/1.2 Georgia, "Times New Roman", serif; margin: 0; }
.lede { color: var(--muted); margin: 0; }
.card { background: var(--panel); border: 1px solid var(--line); border-radius: 10px; padding: 20px; }
.card h2 { font-size: 17px; font-weight: 600; margin: 0 0 4px; }
.card h3 { font-size: 15px; font-weight: 600; margin: 22px 0 4px; }
.source { border-top: 4px solid var(--fg); }
.source > h2 { font: 400 24px/1.2 Georgia, "Times New Roman", serif; margin-bottom: 6px; }
details.card > summary, details.sub > summary { cursor: pointer; font-size: 17px; font-weight: 600; list-style: none; display: flex; align-items: center; gap: 8px; }
details.sub > summary { font-size: 15px; margin-top: 22px; }
details > summary::-webkit-details-marker { display: none; }
details > summary::before { content: "\25B8"; color: var(--muted); font-size: 13px; transition: transform .15s; }
details[open] > summary::before { transform: rotate(90deg); }
details > summary .count { color: var(--muted); font-weight: 400; font-size: 14px; }
details[open] > summary { margin-bottom: 6px; }
.note { color: var(--muted); font-size: 13px; margin: 0 0 10px; }
.controls { display: flex; flex-wrap: wrap; gap: 14px; align-items: center; font-size: 13px; }
.controls select { font: inherit; }
.tiles { display: grid; grid-template-columns: repeat(auto-fit, minmax(140px, 1fr)); gap: 12px; }
.tile { background: var(--panel); border: 1px solid var(--line); border-radius: 10px; padding: 14px 16px; }
.source .tile { background: var(--bg); border-color: transparent; }
.tile .label { color: var(--muted); font-size: 12px; }
.tile .value { font-size: 26px; font-variant-numeric: tabular-nums; margin-top: 2px; }
.tile .sub { color: var(--muted); font-size: 12px; font-variant-numeric: tabular-nums; }
.tile.r-Blue .value { color: var(--blue); }
.tile.r-Purple .value { color: var(--purple); }
.tile.r-Gold .value { color: var(--gold); }
.tablewrap { overflow-x: auto; }
table { border-collapse: collapse; width: 100%; font-variant-numeric: tabular-nums; }
th, td { text-align: right; padding: 5px 8px; border-bottom: 1px solid var(--line); }
th:first-child, td:first-child, th.text, td.text { text-align: left; }
th { color: var(--muted); font-weight: 600; font-size: 12px; white-space: nowrap; }
table.sortable th { cursor: pointer; user-select: none; }
th[data-dir="asc"]::after { content: " \25B4"; }
th[data-dir="desc"]::after { content: " \25BE"; }
td.r-Gold { color: var(--gold); font-weight: 600; }
.verdict { margin: 10px 0 0; font-size: 14px; }
.mapbox { position: relative; }
.mapbox svg { display: block; width: 100%; height: auto; margin: 0 auto; }
.axis { fill: var(--muted); font-size: 11px; }
.axisline { stroke: var(--axis); }
.exit { fill: var(--fg); font-size: 13px; font-weight: 600; pointer-events: none; paint-order: stroke; stroke: var(--panel); stroke-width: 4px; stroke-linejoin: round; }
.tip { position: absolute; pointer-events: none; background: var(--panel); border: 1px solid var(--line); box-shadow: 0 4px 14px rgba(0,0,0,.18); border-radius: 8px; padding: 8px 10px; font-size: 12px; white-space: nowrap; }
.tip b { display: block; margin-bottom: 2px; }
.legend { display: flex; flex-wrap: wrap; gap: 16px; font-size: 12px; color: var(--muted); margin-top: 12px; align-items: center; }
.legend svg { vertical-align: middle; }
.empty { color: var(--muted); font-style: italic; }
footer { color: var(--muted); font-size: 12px; }
</style>
</head>
<body>
<main>
  <h1 id="title"></h1>
  <p class="lede" id="lede"></p>
  <section class="card">
    <div class="controls">
      <label>From <select id="from"></select></label>
      <label>to <select id="to"></select></label>
      <label>Favor of the Gods <select id="favor"><option value="">Any</option><option value="yes">Active</option><option value="no">Not active</option></select></label>
      <label id="modewrap">Mode <select id="mode"><option value="">Both</option><option value="NM">Normal mode</option><option value="HM">Hard mode</option></select></label>
    </div>
  </section>

  <section class="card">
    <h2>Overview</h2>
    <p class="note" id="overviewnote"></p>
    <div class="tiles" id="overview"></div>
  </section>

  <section class="card source">
    <h2>From foes</h2>
    <p class="note">Items dropped by foes you killed. Per hour = for the whole party, over the time farmed.</p>
    <div class="tiles" id="foe-tiles"></div>
    <h3>Foes <span class="note" id="foecount"></span></h3>
    <p class="note">Kills = foes of that kind that dropped at least one item (kills without a drop are not logged, so these are not drop chances per kill). Click a column to sort.</p>
    <div class="tablewrap"><table id="foes" class="sortable"><thead><tr><th class="text" data-key="foe">Foe</th><th data-key="level">Level</th><th data-key="kills">Kills</th><th data-key="items">Items</th><th data-key="blue">Blue %</th><th data-key="purple">Purple %</th><th data-key="gold">Gold %</th><th data-key="golds">Golds</th></tr></thead><tbody></tbody></table></div>
    <h3>Favor of the Gods</h3>
    <div class="tablewrap"><table id="foe-favor"><thead><tr><th class="text">Measure</th><th>Favor active</th><th>Favor not active</th></tr></thead><tbody></tbody></table></div>
    <p class="verdict" id="foe-favorverdict"></p>
    <details class="sub">
      <summary>Gold items from foes <span class="count" id="foe-goldcount"></span></summary>
      <div class="tablewrap"><table id="foe-golds" class="sortable"><thead><tr><th class="text" data-key="when">When</th><th class="text" data-key="name">Item</th><th class="text" data-key="type">Type</th><th data-key="req">Req.</th><th class="text" data-key="attr">Attribute</th><th class="text" data-key="dmg">Damage</th><th class="text" data-key="from">Foe</th></tr></thead><tbody></tbody></table></div>
    </details>
    <details class="sub">
      <summary>Item types from foes <span class="count" id="foe-typecount"></span></summary>
      <div class="tablewrap"><table id="foe-types" class="sortable"><thead><tr><th class="text" data-key="type">Type</th><th data-key="items">Items</th><th data-key="share">Share</th><th data-key="purple">Purples</th><th data-key="gold">Golds</th><th data-key="goldrate">Gold %</th></tr></thead><tbody></tbody></table></div>
    </details>
  </section>

  <section class="card source">
    <h2>From chests</h2>
    <p class="note">Items that came out of chests: the logging account saw the chest message, or the item appeared right next to a chest. Per hour = for the whole party, over the time farmed.</p>
    <div class="tiles" id="chest-tiles"></div>
    <h3>Favor of the Gods</h3>
    <div class="tablewrap"><table id="chest-favor"><thead><tr><th class="text">Measure</th><th>Favor active</th><th>Favor not active</th></tr></thead><tbody></tbody></table></div>
    <p class="verdict" id="chest-favorverdict"></p>
    <details class="sub">
      <summary>Gold items from chests <span class="count" id="chest-goldcount"></span></summary>
      <div class="tablewrap"><table id="chest-golds" class="sortable"><thead><tr><th class="text" data-key="when">When</th><th class="text" data-key="name">Item</th><th class="text" data-key="type">Type</th><th data-key="req">Req.</th><th class="text" data-key="attr">Attribute</th><th class="text" data-key="dmg">Damage</th></tr></thead><tbody></tbody></table></div>
    </details>
    <details class="sub">
      <summary>Item types from chests <span class="count" id="chest-typecount"></span></summary>
      <div class="tablewrap"><table id="chest-types" class="sortable"><thead><tr><th class="text" data-key="type">Type</th><th data-key="items">Items</th><th data-key="share">Share</th><th data-key="purple">Purples</th><th data-key="gold">Golds</th><th data-key="goldrate">Gold %</th></tr></thead><tbody></tbody></table></div>
    </details>
  </section>

  <details class="card">
    <summary>Other loot <span class="count" id="lootcount"></span></summary>
    <p class="note">Trophies, materials, keys, consumables, event items and the like (everything but equipment), counted by quantity.</p>
    <div class="tablewrap"><table id="loot" class="sortable"><thead><tr><th class="text" data-key="name">Item</th><th class="text" data-key="type">Type</th><th data-key="foe">From foes</th><th data-key="chest">From chests</th><th data-key="qty">Total</th><th data-key="perhour">Per hour</th></tr></thead><tbody></tbody></table></div>
  </details>

  <details class="card">
    <summary>By run <span class="count" id="runcount"></span></summary>
    <p class="note" id="runnote"></p>
    <div class="tablewrap"><table id="runs" class="sortable"><thead><tr><th class="text" data-key="start">Start</th><th data-key="minutes">Minutes</th><th data-key="coins">Gold coins</th><th data-key="foeitems">Foe items</th><th data-key="foegold">Foe golds</th><th data-key="chestitems">Chest items</th><th data-key="chestgold">Chest golds</th></tr></thead><tbody></tbody></table></div>
  </details>

  <details class="card">
    <summary>By day</summary>
    <div class="tablewrap"><table id="days" class="sortable"><thead><tr><th class="text" data-key="date">Date</th><th data-key="runs">Runs</th><th data-key="hours">Hours</th><th data-key="coins">Gold coins</th><th data-key="foeitems">Foe items</th><th data-key="foegold">Foe golds</th><th data-key="chestitems">Chest items</th><th data-key="chestgold">Chest golds</th><th data-key="goldh">Golds per hour</th><th data-key="favor">Favor</th></tr></thead><tbody></tbody></table></div>
  </details>

  <details class="card">
    <summary>Who got the drops</summary>
    <p class="note">The player each item was assigned to.</p>
    <div class="tablewrap"><table id="players" class="sortable"><thead><tr><th class="text" data-key="player">Player</th><th data-key="foeitems">Foe items</th><th data-key="foepurple">Foe purples</th><th data-key="foegold">Foe golds</th><th data-key="chestitems">Chest items</th><th data-key="chestgold">Chest golds</th></tr></thead><tbody></tbody></table></div>
  </details>

  <section class="card">
    <h2>Where foes dropped their loot</h2>
    <p class="note" id="mapnote"></p>
    <div class="controls" id="mapcontrols" style="margin: 0 0 10px">
      <label><input type="checkbox" id="showmap" checked> Draw the map</label>
    </div>
    <div class="mapbox" id="map"></div>
    <div class="legend">
      <span><svg width="12" height="12"><circle cx="6" cy="6" r="2.5" style="fill: var(--white); fill-opacity: .6"></circle></svg> White or blue</span>
      <span><svg width="12" height="12"><circle cx="6" cy="6" r="4" style="fill: var(--purple)"></circle></svg> Purple</span>
      <span><svg width="14" height="14"><circle cx="7" cy="7" r="5.5" style="fill: var(--gold); stroke: var(--panel); stroke-width: 1.5"></circle></svg> Gold</span>
      <span id="portallegend"><svg width="14" height="14"><path d="M7,1L13,7L7,13L1,7Z" style="fill: var(--portal)"></path></svg> Exit portal</span>
    </div>
  </section>

  <footer id="footer"></footer>
</main>
<script>
const D = __DATA__;
const col = Object.fromEntries(D.cols.map((c, i) => [c, i]));
const RARITY = {Common: 'White', Enhance: 'Blue', Uncommon: 'Purple', Rare: 'Gold', Unique: 'Green', UniquePvp: 'Green'};
const RANKS = ['White', 'Blue', 'Purple', 'Gold'];
const EQUIPMENT = new Set(['Axe', 'Bow', 'Daggers', 'Hammer', 'Offhand', 'Scythe', 'Shield', 'Spear', 'Staff', 'Sword', 'Wand']);
const RUN_GAP_MS = 10 * 60 * 1000, RUN_PAUSE_MS = 60 * 1000, RUN_ID_DROP = 200;
const NOT_A_PLAYER = new Set(['me', 'other', 'free']);
const ONE_DECIMAL = new Set(['blue', 'purple', 'gold', 'goldrate', 'perhour', 'hours', 'goldh', 'minutes']);

const ALL = D.rows.map((r) => {
  const g = (k) => (col[k] === undefined ? '' : r[col[k]] || '');
  const coins = g('rarity') === '';
  return {
    date: g('date'), time: g('time'), t: Date.parse(`${g('date')}T${g('time')}`), mode: g('mode'), favor: g('favor'),
    id: Number(g('item_id')) || 0, runId: g('run_id'), source: g('source'), name: g('name'), qty: Number(g('quantity')) || 1, value: Number(g('value')) || 0, coins,
    rarity: coins ? '' : (RARITY[g('rarity')] || g('rarity')), type: g('item_type'), player: g('assigned_to'),
    foe: g('foe_name'), level: Number(g('foe_level')) || 0, agent: g('foe_agent_id'),
    x: Number(g('foe_x')), y: Number(g('foe_y')), hasPos: g('foe_x') !== '' && g('foe_agent_id') !== '',
    req: Number(g('req_value')) || 0, attr: g('req_attribute'), dmg: g('damage_max') ? `${g('damage_min')}-${g('damage_max')}` : '',
  };
}).filter((r) => !Number.isNaN(r.t)).sort((a, b) => a.t - b.t);

const text = (id, s) => { document.getElementById(id).textContent = s; };
const pct = (a, b) => (b ? (100 * a / b).toFixed(1) + '%' : '\u2014');
const perHour = (n, h, digits = 1) => (h ? (n / h).toFixed(digits) : '\u2014');
const fmt = (n) => n.toLocaleString('en-US');
const isEquipment = (r) => EQUIPMENT.has(r.type);
)TPL",
R"TPL(const count = (rows, f) => rows.reduce((n, r) => n + (f(r) ? 1 : 0), 0);
const sumCoins = (rows) => rows.reduce((s, r) => s + (r.coins ? r.value : 0), 0);
const fromFoe = (r) => !r.coins && r.source === 'foe';
const fromChest = (r) => !r.coins && r.source === 'chest';
const round1 = (v) => Math.round(10 * v) / 10;

// Drops logged with a run_id: one run per map entry. Older drops have none, but item numbers start low again on a new
// visit to the map, so a big step down between two foe drops means a new run, starting after the longest pause between them.
function markRuns(rows) {
  const starts = new Set([0]);
  let last = -1;
  for (let i = 0; i < rows.length; i++) {
    const r = rows[i], before = rows[i - 1];
    if (i && (r.runId !== before.runId || (!r.runId && r.t - before.t > RUN_GAP_MS))) { starts.add(i); last = -1; }
    if (r.runId || r.coins || r.source === 'chest' || !r.id) continue;
    if (last >= 0 && rows[last].id - r.id > RUN_ID_DROP) {
      let cut = i;
      for (let j = last + 1; j < i; j++) if (rows[j].t - rows[j - 1].t > rows[cut].t - rows[cut - 1].t) cut = j;
      if (rows[cut].t - rows[cut - 1].t >= RUN_PAUSE_MS) starts.add(cut);
    }
    last = i;
  }
  let run = null;
  rows.forEach((r, i) => {
    if (starts.has(i)) {
      const m = /^(\d{4})(\d\d)(\d\d)-(\d\d)(\d\d)(\d\d)$/.exec(r.runId);
      run = {first: r, start: m ? Math.min(r.t, Date.parse(`${m[1]}-${m[2]}-${m[3]}T${m[4]}:${m[5]}:${m[6]}`)) : r.t};
    }
    r.run = run;
  });
}
function runsOf(rows) {
  const out = new Map();
  for (const r of rows) {
    const known = out.get(r.run);
    if (known) { known.end = r.t; known.rows.push(r); } else out.set(r.run, {start: r === r.run.first ? r.run.start : r.t, end: r.t, rows: [r]});
  }
  return [...out.values()];
}
const hoursOf = (rows) => runsOf(rows).reduce((h, s) => h + (s.end - s.start), 0) / 3600000;

function erfc(x) {
  const t = 1 / (1 + 0.5 * Math.abs(x));
  const y = t * Math.exp(-x * x - 1.26551223 + t * (1.00002368 + t * (0.37409196 + t * (0.09678418 + t * (-0.18628806 + t * (0.27886807
    + t * (-1.13520398 + t * (1.48851587 + t * (-0.82215223 + t * 0.17087277)))))))));
  return x >= 0 ? y : 2 - y;
}
function twoRates(a, n, b, m) {
  if (!n || !m || a + b === 0) return null;
  const p = (a + b) / (n + m);
  const se = Math.sqrt(p * (1 - p) * (1 / n + 1 / m));
  return se ? erfc(Math.abs(a / n - b / m) / se / Math.SQRT2) : null;
}
const verdictOf = (p) => (p < 0.01 ? 'very likely a real difference'
  : p < 0.05 ? 'probably a real difference, but check again with more data'
  : 'could easily be chance');

function sortableTable(id, cols, start, cellClass) {
  const table = document.getElementById(id);
  const body = table.tBodies[0];
  let rows = [], key = start.key, dir = start.dir;
  const render = () => {
    const sorted = rows.slice().sort((a, b) => {
      const va = a[key], vb = b[key];
      const c = typeof va === 'number' ? va - vb : String(va).localeCompare(String(vb));
      return dir === 'asc' ? c : -c;
    });
    body.replaceChildren();
    if (!sorted.length) {
      const td = body.insertRow().insertCell();
      td.colSpan = cols.length;
      td.className = 'text empty';
      td.textContent = 'Nothing in the selected period.';
    }
    for (const r of sorted) {
      const tr = body.insertRow();
      for (const c of cols) {
        const td = tr.insertCell();
        const v = r[c];
        td.textContent = typeof v !== 'number' ? String(v) : ONE_DECIMAL.has(c) ? v.toFixed(1) : v.toLocaleString('en-US');
        if (typeof v !== 'number') td.className = 'text';
        if (cellClass) { const extra = cellClass(r, c); if (extra) td.classList.add(extra); }
      }
    }
    for (const th of table.tHead.rows[0].cells) {
      if (th.dataset.key === key) th.dataset.dir = dir; else delete th.dataset.dir;
    }
  };
  for (const th of table.tHead.rows[0].cells) {
    th.addEventListener('click', () => {
      if (th.dataset.key === key) dir = dir === 'asc' ? 'desc' : 'asc';
      else { key = th.dataset.key; dir = th.classList.contains('text') ? 'asc' : 'desc'; }
      render();
    });
  }
  return (newRows) => { rows = newRows; render(); };
}

function groupBy(rows, key) {
  const m = new Map();
  for (const r of rows) {
    const k = key(r);
    if (!m.has(k)) m.set(k, []);
    m.get(k).push(r);
  }
  return m;
}
const rarityCounts = (rows) => Object.fromEntries(RANKS.map((k) => [k, count(rows, (r) => r.rarity === k)]));
const pctNum = (a, b) => (b ? round1(100 * a / b) : 0);

function fillTiles(id, list) {
  const box = document.getElementById(id);
  box.replaceChildren();
  for (const [label, value, sub, rarity] of list) {
    const d = document.createElement('div');
    d.className = 'tile' + (rarity ? ' r-' + rarity : '');
    for (const [cls, s] of [['label', label], ['value', value], ['sub', sub]]) {
      const e = document.createElement('div');
      e.className = cls;
      e.textContent = s;
      d.append(e);
    }
    box.append(d);
  }
}

function overview(rows, hours) {
  const items = rows.filter((r) => !r.coins);
  const rc = rarityCounts(items), coins = sumCoins(rows), runs = runsOf(rows).length;
  const rates = (n, digits = 1) => `${perHour(n, hours, digits)} per hour \u00b7 ${perHour(n, runs, digits)} per run`;
  fillTiles('overview', [
    ['Runs', fmt(runs), runs ? `${(60 * hours / runs).toFixed(1)} min on average` : ''],
    ['Time farmed', hours.toFixed(1) + ' h', 'inside the map'],
    ['Gold coins', fmt(coins), rates(coins, 0)],
    ['All items', fmt(items.length), rates(items.length)],
    ['Purple items', fmt(rc.Purple), rates(rc.Purple), 'Purple'],
    ['Gold items', fmt(rc.Gold), rates(rc.Gold), 'Gold'],
  ]);
  const foe = count(items, fromFoe), chest = count(items, fromChest), other = items.length - foe - chest;
  text('overviewnote', `Foes and chests together: ${fmt(foe)} items from foes, ${fmt(chest)} from chests`
    + (other ? `, and ${fmt(other)} whose source was not recorded (logged by an older version), which only count here.` : '.'));
}

function sourceTiles(id, items, hours, withWhites) {
  const rc = rarityCounts(items);
  const tile = (label, rarity) => [label, fmt(rc[rarity]), `${pct(rc[rarity], items.length)} \u00b7 ${perHour(rc[rarity], hours)} per hour`, rarity];
  fillTiles(id, [
    ['Items', fmt(items.length), `${perHour(items.length, hours)} per hour`],
    ...(withWhites ? [tile('White', 'White'), tile('Blue', 'Blue')] : []),
    tile('Purple', 'Purple'),
    tile('Gold', 'Gold'),
  ]);
}

function favorTable(prefix, rows, isSource) {
  const body = document.getElementById(`${prefix}-favor`).tBodies[0];
  body.replaceChildren();
  const side = (f) => {
    const rs = rows.filter((r) => r.favor === f);
    const items = rs.filter(isSource);
    return {hours: hoursOf(rs), items, rc: rarityCounts(items)};
  };
  const yes = side('yes'), no = side('no');
  const measures = [
    ['Time farmed (hours)', (s) => s.hours.toFixed(1)],
    ['Items', (s) => fmt(s.items.length)],
    ['Items per hour', (s) => perHour(s.items.length, s.hours)],
    ...(prefix === 'foe' ? [['Blue %', (s) => pct(s.rc.Blue, s.items.length)]] : []),
    ['Purple %', (s) => pct(s.rc.Purple, s.items.length)],
    ['Gold %', (s) => pct(s.rc.Gold, s.items.length)],
    ['Golds per hour', (s) => perHour(s.rc.Gold, s.hours)],
  ];
  for (const [label, show] of measures) {
    const tr = body.insertRow();
    tr.insertCell().textContent = label;
    tr.cells[0].className = 'text';
    tr.insertCell().textContent = show(yes);
    tr.insertCell().textContent = show(no);
  }
  const p = twoRates(yes.rc.Gold, yes.items.length, no.rc.Gold, no.items.length);
  text(`${prefix}-favorverdict`, p === null ? 'Needs drops both with and without favor to compare.'
    : `Gold rate ${pct(yes.rc.Gold, yes.items.length)} with favor vs ${pct(no.rc.Gold, no.items.length)} without: ${verdictOf(p)} (p = ${p.toFixed(3)}).`);
}

const goldClass = (r, c) => (c === 'name' ? 'r-Gold' : '');
const setFoes = sortableTable('foes', ['foe', 'level', 'kills', 'items', 'blue', 'purple', 'gold', 'golds'], {key: 'items', dir: 'desc'});
const setGolds = {
  foe: sortableTable('foe-golds', ['when', 'name', 'type', 'req', 'attr', 'dmg', 'from'], {key: 'when', dir: 'desc'}, goldClass),
  chest: sortableTable('chest-golds', ['when', 'name', 'type', 'req', 'attr', 'dmg'], {key: 'when', dir: 'desc'}, goldClass),
};
const setTypes = {
  foe: sortableTable('foe-types', ['type', 'items', 'share', 'purple', 'gold', 'goldrate'], {key: 'items', dir: 'desc'}),
  chest: sortableTable('chest-types', ['type', 'items', 'share', 'purple', 'gold', 'goldrate'], {key: 'items', dir: 'desc'}),
};
const setLoot = sortableTable('loot', ['name', 'type', 'foe', 'chest', 'qty', 'perhour'], {key: 'qty', dir: 'desc'});
const setDays = sortableTable('days', ['date', 'runs', 'hours', 'coins', 'foeitems', 'foegold', 'chestitems', 'chestgold', 'goldh', 'favor'], {key: 'date', dir: 'desc'});
const setRuns = sortableTable('runs', ['start', 'minutes', 'coins', 'foeitems', 'foegold', 'chestitems', 'chestgold'], {key: 'start', dir: 'desc'});
const setPlayers = sortableTable('players', ['player', 'foeitems', 'foepurple', 'foegold', 'chestitems', 'chestgold'], {key: 'foeitems', dir: 'desc'});

function goldsAndTypes(prefix, items) {
  const golds = items.filter((r) => r.rarity === 'Gold');
  text(`${prefix}-goldcount`, `(${golds.length})`);
  setGolds[prefix](golds.map((r) => ({
    when: `${r.date} ${r.time.slice(0, 5)}`, name: r.name, type: r.type, req: r.req || '', attr: r.attr, dmg: r.dmg, from: r.foe || '?',
  })));
  const types = [...groupBy(items, (r) => r.type || 'Unknown')].map(([type, rs]) => {
    const rc = rarityCounts(rs);
    return {type, items: rs.length, share: pct(rs.length, items.length), purple: rc.Purple, gold: rc.Gold, goldrate: pctNum(rc.Gold, rs.length)};
  });
  text(`${prefix}-typecount`, `(${types.length} types)`);
  setTypes[prefix](types);
}

function foeTable(items) {
  const foes = [...groupBy(items.filter((r) => r.foe), (r) => r.foe)].map(([foe, rs]) => {
    const rc = rarityCounts(rs);
    return {
      foe, level: Math.max(...rs.map((r) => r.level)), kills: new Set(rs.map((r) => `${r.run.start}|${r.agent}`)).size, items: rs.length,
      blue: pctNum(rc.Blue, rs.length), purple: pctNum(rc.Purple, rs.length), gold: pctNum(rc.Gold, rs.length), golds: rc.Gold,
    };
  });
  text('foecount', `(${foes.length})`);
  setFoes(foes);
}

function lootTable(items, hours) {
  setLoot([...groupBy(items.filter((r) => !isEquipment(r)), (r) => r.name.replace(/^\d+ /, ''))].map(([name, rs]) => {
    const qty = (f) => rs.reduce((s, r) => s + (f(r) ? r.qty : 0), 0);
    const total = qty(() => true);
    return {name, type: rs[0].type, foe: qty(fromFoe), chest: qty(fromChest), qty: total, perhour: hours ? round1(total / hours) : 0};
  }));
  text('lootcount', `(${new Set(items.filter((r) => !isEquipment(r)).map((r) => r.name.replace(/^\d+ /, ''))).size} kinds)`);
}

function dayTable(rows) {
  setDays([...groupBy(rows, (r) => r.date)].map(([date, rs]) => {
    const foe = rs.filter(fromFoe), chest = rs.filter(fromChest), hours = hoursOf(rs);
    const golds = count(rs, (r) => r.rarity === 'Gold');
    return {
      date, runs: runsOf(rs).length, hours: round1(hours), coins: sumCoins(rs), foeitems: foe.length, foegold: count(foe, (r) => r.rarity === 'Gold'),
      chestitems: chest.length, chestgold: count(chest, (r) => r.rarity === 'Gold'), goldh: hours ? round1(golds / hours) : 0,
      favor: pct(count(rs, (r) => r.favor === 'yes'), rs.length),
    };
  }));
}

function runTable(rows) {
  const runs = runsOf(rows);
  text('runcount', `(${runs.length})`);
  setRuns(runs.map(({start, end, rows: rs}) => {
    const foe = rs.filter(fromFoe), chest = rs.filter(fromChest);
    const at = new Date(start - new Date(start).getTimezoneOffset() * 60000).toISOString();
    return {
      start: `${at.slice(0, 10)} ${at.slice(11, 16)}`, minutes: round1((end - start) / 60000), coins: sumCoins(rs),
      foeitems: foe.length, foegold: count(foe, (r) => r.rarity === 'Gold'), chestitems: chest.length, chestgold: count(chest, (r) => r.rarity === 'Gold'),
    };
  }));
}

function playerTable(items) {
  setPlayers([...groupBy(items.filter((r) => r.player && !NOT_A_PLAYER.has(r.player)), (r) => r.player)].map(([player, rs]) => {
    const foe = rs.filter(fromFoe), chest = rs.filter(fromChest);
    return {
      player, foeitems: foe.length, foepurple: count(foe, (r) => r.rarity === 'Purple'), foegold: count(foe, (r) => r.rarity === 'Gold'),
      chestitems: chest.length, chestgold: count(chest, (r) => r.rarity === 'Gold'),
    };
  }));
}

const SVG = 'http://www.w3.org/2000/svg';
function el(tag, attrs, parent) {
  const e = document.createElementNS(SVG, tag);
  for (const [k, v] of Object.entries(attrs)) e.setAttribute(k, v);
  if (parent) parent.append(e);
  return e;
}
const MAP = D.map || null;
const TRAPS = MAP ? (MAP.planes || []).flat() : [];
const EXITS = D.exits || [];
const PORTALS = MAP ? (MAP.portals || []).map(([x, y]) => {
  const e = EXITS.find((e) => Math.hypot(e[0] - x, e[1] - y) < 300);
  return [x, y, e ? e[2] : null, e ? !!e[3] : false];
}).concat(EXITS
  .filter((e) => !e[3] && !(MAP.portals || []).some(([x, y]) => Math.hypot(e[0] - x, e[1] - y) < 300))
  .map((e) => [e[0], e[1], e[2], false, true])) : [];
const DEATHS = ALL.filter((r) => fromFoe(r) && r.hasPos);
const showMap = document.getElementById('showmap');
if (!MAP) document.getElementById('mapcontrols').hidden = true;
text('mapnote', MAP
  ? 'Each dot is where a foe died and dropped something; north is up. The grey shape is the walkable ground, taken from the game. Exit names are guessed from the world map, confirmed when you walk through them, and can be changed in the plugin window (Exit names). Point at a gold dot or a portal for details.'
)TPL",
R"TPL(  : 'Each dot is where a foe died and dropped something; north is up. To draw the real map under the dots, press "Export map shape" in the plugin while you are on this map, then make the page again.');

function drawMap(items) {
  const box = document.getElementById('map');
  box.replaceChildren();
  const withGround = MAP && showMap.checked;
  document.getElementById('portallegend').hidden = !withGround;
  if (!DEATHS.length && !withGround) { box.textContent = 'No foe positions logged yet.'; return; }
  const xs = DEATHS.map((r) => r.x), ys = DEATHS.map((r) => r.y);
  if (withGround) {
    for (const t of TRAPS) xs.push(t[0], t[1], t[3], t[4]), ys.push(t[2], t[5]);
    for (const p of PORTALS) xs.push(p[0]), ys.push(p[1]);
  }
  const PAD = withGround ? 600 : 300;
  const x0 = Math.min(...xs) - PAD, x1 = Math.max(...xs) + PAD, y0 = Math.min(...ys) - PAD, y1 = Math.max(...ys) + PAD;
  const W = Math.max(280, box.clientWidth || 900);
  const iw = Math.min(W, 860 * (x1 - x0) / (y1 - y0)), ih = iw * (y1 - y0) / (x1 - x0);
  const X = (v) => (v - x0) / (x1 - x0) * iw, Y = (v) => ih - (v - y0) / (y1 - y0) * ih;
  const f = (v) => v.toFixed(1);
  const svg = el('svg', {viewBox: `0 0 ${f(iw)} ${f(ih)}`, role: 'img', 'aria-label': `Where foes dropped their loot in ${D.name}`}, box);
  svg.style.maxWidth = iw + 'px';
  if (withGround) {
    let d = '';
    for (const t of TRAPS) d += `M${f(X(t[0]))},${f(Y(t[2]))}L${f(X(t[1]))},${f(Y(t[2]))}L${f(X(t[4]))},${f(Y(t[5]))}L${f(X(t[3]))},${f(Y(t[5]))}Z`;
    el('path', {d, style: 'fill: var(--ground); stroke: var(--ground); stroke-width: .8px; stroke-linejoin: round'}, el('g', {opacity: .35}, svg));
  }
  const tip = document.createElement('div');
  tip.className = 'tip';
  tip.hidden = true;
  box.append(tip);
  const showTip = (ev, title, lines) => {
    tip.replaceChildren();
    const b = document.createElement('b');
    b.textContent = title;
    tip.append(b);
    for (const t of lines) { const div = document.createElement('div'); div.textContent = t; tip.append(div); }
    tip.hidden = false;
    const r = box.getBoundingClientRect();
    const px = ev.clientX - r.left, py = ev.clientY - r.top;
    tip.style.left = Math.min(Math.max(0, px + 12), box.clientWidth - tip.offsetWidth) + 'px';
    tip.style.top = (py - tip.offsetHeight - 10 < 0 ? py + 14 : py - tip.offsetHeight - 10) + 'px';
  };
  const hover = (node, title, lines) => {
    node.addEventListener('pointerenter', (ev) => showTip(ev, title, lines));
    node.addEventListener('pointermove', (ev) => showTip(ev, title, lines));
    node.addEventListener('pointerleave', () => { tip.hidden = true; });
  };
  const pos = items.filter((r) => fromFoe(r) && r.hasPos);
  for (const d of pos.filter((r) => r.rarity === 'White' || r.rarity === 'Blue')) {
    el('circle', {cx: f(X(d.x)), cy: f(Y(d.y)), r: 2.5, style: 'fill: var(--white); fill-opacity: .6'}, svg);
  }
  for (const d of pos.filter((r) => r.rarity === 'Purple')) {
    el('circle', {cx: f(X(d.x)), cy: f(Y(d.y)), r: 4, style: 'fill: var(--purple); fill-opacity: .9'}, svg);
  }
  for (const d of pos.filter((r) => r.rarity === 'Gold')) {
    const c = el('circle', {cx: f(X(d.x)), cy: f(Y(d.y)), r: 6, style: 'fill: var(--gold); stroke: var(--panel); stroke-width: 1.5px'}, svg);
    hover(c, d.name, [d.foe, `${d.date} ${d.time.slice(0, 5)}`]);
  }
  if (!withGround) return;
  for (const [px, py, exit, guessed, spawn] of PORTALS) {
    const p = el('path', {d: 'M0,-8L8,0L0,8L-8,0Z', transform: `translate(${f(X(px))},${f(Y(py))})`, style: 'fill: var(--portal); stroke: var(--panel); stroke-width: 2px'}, svg);
    hover(p, exit ? (guessed ? `Probably leads to ${exit}` : `Exit to ${exit}`) : 'Portal (destination unknown yet)',
      guessed ? [`X ${px}, Y ${py}`, 'Guessed from the world map; walk through it once to confirm.']
        : spawn ? [`X ${px}, Y ${py}`, `Where you arrive from ${exit}; its portal is close by.`] : [`X ${px}, Y ${py}`]);
  }
  const groups = new Map();
  for (const [px, py, exit] of PORTALS) {
    if (!exit) continue;
    if (!groups.has(exit)) groups.set(exit, []);
    groups.get(exit).push([X(px), Y(py)]);
  }
  for (const [exit, pts] of groups) {
    const ex = pts.reduce((a, p) => a + p[0], 0) / pts.length, ey = pts.reduce((a, p) => a + p[1], 0) / pts.length;
    el('text', {x: Math.min(Math.max(ex, 55), iw - 55), y: ey < 24 ? ey + 24 : ey - 12, 'text-anchor': 'middle', class: 'exit'}, svg).textContent = exit;
  }
}

const pickFrom = document.getElementById('from'), pickTo = document.getElementById('to');
const pickFavor = document.getElementById('favor'), pickMode = document.getElementById('mode');
const dates = [...new Set(ALL.map((r) => r.date))];
for (const d of dates) { pickFrom.add(new Option(d, d)); pickTo.add(new Option(d, d)); }
pickTo.value = dates[dates.length - 1] || '';
if (new Set(ALL.map((r) => r.mode).filter(Boolean)).size < 2) document.getElementById('modewrap').hidden = true;
markRuns(ALL);
text('runnote', 'A run is one visit to the map, up to its last drop.'
  + (ALL.some((r) => !r.runId) ? ' Older drops were logged without the time you entered the map: their runs are worked out from the item numbers, which start low again on each visit, and begin at the first drop.' : ''));

let shownItems = [];
function update() {
  const inPeriod = ALL.filter((r) => r.date >= pickFrom.value && r.date <= pickTo.value && (!pickMode.value || r.mode === pickMode.value));
  const rows = inPeriod.filter((r) => !pickFavor.value || r.favor === pickFavor.value);
  const hours = hoursOf(rows);
  const items = rows.filter((r) => !r.coins);
  const foe = items.filter(fromFoe), chest = items.filter(fromChest);
  overview(rows, hours);
  sourceTiles('foe-tiles', foe, hours, true);
  sourceTiles('chest-tiles', chest, hours, false);
  foeTable(foe);
  goldsAndTypes('foe', foe);
  goldsAndTypes('chest', chest);
  favorTable('foe', inPeriod, fromFoe);
  favorTable('chest', inPeriod, fromChest);
  lootTable(items, hours);
  runTable(rows);
  dayTable(rows);
  playerTable(items);
  shownItems = items;
  drawMap(items);
}
for (const p of [pickFrom, pickTo, pickFavor, pickMode]) p.addEventListener('change', update);
showMap.addEventListener('change', () => drawMap(shownItems));

document.title = `${D.name}: farm drops`;
text('title', D.name);
text('lede', ALL.length
  ? `${fmt(ALL.length)} drops logged from ${dates[0]} to ${dates[dates.length - 1]}. A new run starts each time you enter the map; time in towns between runs is not counted.`
  : 'No drops logged on this map yet.');
text('footer', `Tongtong\u2019s legacy \u00b7 made ${D.generated}`);
update();
</script>
</body>
</html>
)TPL"
};
