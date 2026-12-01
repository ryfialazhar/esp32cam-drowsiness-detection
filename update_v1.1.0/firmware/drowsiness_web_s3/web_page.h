// Web page served by the ESP32-S3 at http://192.168.4.1
// Shows the camera frame, the class scores and the alarm state, updated live.
#pragma once

static const char WEB_PAGE[] = R"rawliteral(
<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Deteksi Kantuk</title>
<style>
  :root{--bg:#0f1418;--card:#182027;--line:#26313a;--fg:#e8eef2;--muted:#8a9aa6;
        --ok:#2fbf71;--warn:#f2b134;--bad:#ef4a4a;--accent:#4aa3ff}
  *{box-sizing:border-box}
  body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
  main{max-width:880px;margin:0 auto;padding:16px;display:grid;gap:14px}
  header{display:flex;justify-content:space-between;align-items:center}
  h1{font-size:1.15rem;margin:0;letter-spacing:.01em}
  .conn{font-size:.8rem;color:var(--muted);display:flex;align-items:center;gap:6px}
  .dot{width:9px;height:9px;border-radius:50%;background:var(--bad)}
  .dot.on{background:var(--ok)}
  .grid{display:grid;gap:14px;grid-template-columns:1fr}
  @media(min-width:760px){.grid{grid-template-columns:1.25fr 1fr}}
  .card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:14px;min-width:0}
  .state{border-radius:12px;padding:18px 16px;text-align:center;transition:background .2s}
  .state .big{font-size:2.3rem;font-weight:800;letter-spacing:.06em}
  .state .sub{font-size:.9rem;opacity:.9}
  .s-ok{background:#163b28;color:#c9f3da}
  .s-warn{background:#4a3712;color:#ffe3a8}
  .s-bad{background:#5a1717;color:#ffd0d0;animation:pulse 1s infinite}
  @keyframes pulse{50%{background:#7a1f1f}}
  @media(prefers-reduced-motion:reduce){.s-bad{animation:none}}
  .cam{position:relative;width:100%;aspect-ratio:4/3;background:#000;border-radius:10px;overflow:hidden}
  .cam img{width:100%;height:100%;object-fit:contain;display:block}
  .cam .tag{position:absolute;left:8px;top:8px;background:rgba(0,0,0,.6);padding:2px 8px;border-radius:6px;font-size:.75rem}
  .label{display:flex;justify-content:space-between;font-size:.85rem;color:var(--muted);margin:10px 0 4px}
  .label b{color:var(--fg);font-variant-numeric:tabular-nums}
  .bar{position:relative;height:12px;background:#0b1013;border-radius:6px;overflow:hidden}
  .bar i{display:block;height:100%;width:0;border-radius:6px;transition:width .15s}
  .bar .thr{position:absolute;top:-2px;bottom:-2px;width:2px;background:var(--fg);opacity:.7}
  .f i{background:var(--ok)} .k i{background:var(--warn)} .t i{background:var(--bad)}
  canvas{width:100%;height:110px;display:block}
  .stats{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin-top:4px}
  .stat{background:#0b1013;border-radius:8px;padding:8px}
  .stat .v{font-size:1.1rem;font-weight:700;font-variant-numeric:tabular-nums}
  .stat .n{font-size:.72rem;color:var(--muted);text-transform:uppercase;letter-spacing:.05em}
  button[hidden]{display:none}
  button{width:100%;margin-top:12px;padding:11px;border:0;border-radius:10px;font:600 .95rem system-ui,sans-serif;
         background:var(--accent);color:#06121f;cursor:pointer}
  button.muted{background:#3a4650;color:var(--fg)}
  h2{font-size:.85rem;margin:0 0 6px;color:var(--muted);text-transform:uppercase;letter-spacing:.06em}
  .form{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:8px 10px}
  .form label{font-size:.78rem;color:var(--muted);display:grid;gap:3px}
  .form input,.form select{background:#0b1013;color:var(--fg);border:1px solid var(--line);border-radius:8px;padding:8px;font:inherit;min-width:0}
  .row2{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:12px}
  .row2 button,.row3 button{margin-top:0}
  .row3{display:grid;grid-template-columns:repeat(3,1fr);gap:8px;margin-top:12px}
  button.lab-f{background:#2fbf71;color:#04140b} button.lab-k{background:#f2b134;color:#1b1203}
  button.ghost{background:#26313a;color:var(--fg)} button.danger{background:#5a1717;color:#ffd0d0}
  button:disabled{opacity:.45;cursor:not-allowed}
  .recinfo{margin-top:10px;padding:12px;border-radius:10px;background:#0b1013;text-align:center;font-weight:700;font-size:1.05rem}
  .recinfo.on{background:#5a1717;color:#ffd0d0} .recinfo.wait{background:#4a3712;color:#ffe3a8}
  table{width:100%;border-collapse:collapse;font-size:.82rem;margin-top:6px;font-variant-numeric:tabular-nums}
  th,td{text-align:left;padding:5px 6px;border-bottom:1px solid var(--line)} th{color:var(--muted);font-weight:600}
  .tbl{overflow-x:auto}
  h3{font-size:.78rem;margin:14px 0 2px;color:var(--muted);text-transform:uppercase;letter-spacing:.05em}
  .note{font-size:.78rem;color:var(--muted);margin-top:10px}
  footer{font-size:.75rem;color:var(--muted);text-align:center}
</style>
</head>
<body>
<main>
  <header>
    <h1>Deteksi Kantuk &middot; ESP32-S3</h1>
    <div class="conn"><span class="dot" id="dot"></span><span id="conn">Menghubungkan...</span></div>
  </header>

  <div class="state s-ok" id="state">
    <div class="big" id="stateText">-</div>
    <div class="sub" id="stateSub">Menunggu data dari kamera</div>
  </div>

  <div class="grid">
    <div class="card">
      <div class="cam"><img id="cam" alt="Gambar kamera"><span class="tag" id="camTag">kamera</span></div>
    </div>

    <div class="card">
      <h2>Skor model</h2>
      <div class="label"><span>Fokus (mata terbuka)</span><b id="fv">0%</b></div>
      <div class="bar f"><i id="fb"></i></div>
      <div class="label"><span>Kantuk (mata tertutup)</span><b id="kv">0%</b></div>
      <div class="bar k"><i id="kb"></i><span class="thr" id="thr"></span></div>
      <div class="label"><span>Lama kantuk sebelum alarm</span><b id="tv">0,0 / 1,5 s</b></div>
      <div class="bar t"><i id="tb"></i></div>
      <button id="mute">Matikan buzzer</button>
    </div>
  </div>

  <div class="card">
    <h2>Skor kantuk 60 detik terakhir</h2>
    <canvas id="chart"></canvas>
    <div class="stats">
      <div class="stat"><div class="v" id="cls">-</div><div class="n">Inferensi (ms)</div></div>
      <div class="stat"><div class="v" id="fps">-</div><div class="n">Frame / detik</div></div>
      <div class="stat"><div class="v" id="bri">-</div><div class="n">Kecerahan</div></div>
      <div class="stat"><div class="v" id="dsp">-</div><div class="n">DSP (ms)</div></div>
      <div class="stat"><div class="v" id="frm">-</div><div class="n">Jumlah frame</div></div>
      <div class="stat"><div class="v" id="up">-</div><div class="n">Waktu aktif</div></div>
    </div>
  </div>

  <div class="card" id="test">
    <h2>Pengujian langsung &amp; perekaman data</h2>
    <div class="form">
      <label>ID subjek<input id="subj" value="S01" maxlength="12"></label>
      <label>Kondisi cahaya<select id="cond">
        <option>terang</option><option>sedang</option><option>redup</option>
        <option>cahaya-samping</option><option>membelakangi-cahaya</option></select></label>
      <label>Kacamata<select id="glass"><option>tidak</option><option>ya</option></select></label>
      <label>Jarak ke kamera (cm)<input id="dist" type="number" value="50" min="10" max="300"></label>
      <label>Durasi segmen<select id="segdur">
        <option value="5">5 detik</option><option value="10" selected>10 detik</option>
        <option value="20">20 detik</option></select></label>
    </div>
    <div class="row2">
      <button class="lab-f" id="recOpen">Rekam: mata TERBUKA</button>
      <button class="lab-k" id="recClosed">Rekam: mata TERTUTUP</button>
    </div>
    <div class="recinfo" id="recInfo">Siap merekam</div>
    <button class="ghost" id="recStop" hidden>Hentikan segmen</button>

    <h3>Ringkasan (tanpa 1 detik transisi di awal segmen)</h3>
    <div class="stats">
      <div class="stat"><div class="v" id="tN">0</div><div class="n">Frame uji</div></div>
      <div class="stat"><div class="v" id="tAcc">-</div><div class="n">Akurasi</div></div>
      <div class="stat"><div class="v" id="tSeg">0</div><div class="n">Segmen</div></div>
      <div class="stat"><div class="v" id="tAccF">-</div><div class="n">Benar saat terbuka</div></div>
      <div class="stat"><div class="v" id="tAccK">-</div><div class="n">Benar saat tertutup</div></div>
      <div class="stat"><div class="v" id="tAlarm">-</div><div class="n">Alarm muncul / palsu</div></div>
    </div>
    <h3>Matriks konfusi</h3>
    <div class="tbl"><table>
      <tr><th>Sebenarnya \ Prediksi</th><th>fokus</th><th>kantuk</th></tr>
      <tr><td>fokus (terbuka)</td><td id="cFF">0</td><td id="cFK">0</td></tr>
      <tr><td>kantuk (tertutup)</td><td id="cKF">0</td><td id="cKK">0</td></tr>
    </table></div>
    <h3>Per subjek dan kondisi</h3>
    <div class="tbl"><table id="tGroup"></table></div>
    <h3>Segmen terakhir</h3>
    <div class="tbl"><table id="tSegs"></table></div>

    <div class="row3">
      <button id="dlZip">Unduh ZIP</button>
      <button class="ghost" id="dlCsv">Unduh CSV</button>
      <button class="danger" id="clear">Hapus data</button>
    </div>
    <div class="note" id="store">Data disimpan di browser ini sampai dihapus.</div>
    <div class="note">Cara pakai: isi ID subjek dan kondisi, tekan tombol rekam, lalu subjek mengikuti bunyi:
      3 bunyi pendek = bersiap, 1 bunyi panjang = mulai (tahan mata sesuai tombol), 2 bunyi = selesai.
      ZIP berisi <b>data.csv</b>, <b>segmen.csv</b> dan gambar per label (<b>images/fokus</b>, <b>images/kantuk</b>) yang bisa langsung diunggah ke Edge Impulse.</div>
  </div>

  <footer>Model MobileNetV2 0.35 (int8, Edge Impulse) dengan perbaikan kernel ESP-NN (FC + CONV S3) &middot; Universitas Tadulako</footer>
</main>

<script>
const $ = id => document.getElementById(id);
const hist = [];            // [time, kantuk]
let thr = 0.7, dur = 1500, muted = false, lastOk = 0;

function pct(x){ return Math.round(x * 100) + "%"; }
function fmtUp(s){ const h = Math.floor(s/3600), m = Math.floor(s%3600/60); return h ? h+"j "+m+"m" : m+"m "+(s%60)+"d"; }

function render(d){
  thr = d.threshold; dur = d.duration_ms; muted = d.muted;
  $("fv").textContent = pct(d.fokus);  $("fb").style.width = pct(d.fokus);
  $("kv").textContent = pct(d.kantuk); $("kb").style.width = pct(d.kantuk);
  $("thr").style.left = pct(thr);
  const t = Math.min(d.drowsy_ms, dur);
  $("tv").textContent = (t/1000).toFixed(1).replace(".", ",") + " / " + (dur/1000).toFixed(1).replace(".", ",") + " s";
  $("tb").style.width = (100 * t / dur) + "%";

  const st = $("state");
  if (d.alarm) {
    st.className = "state s-bad"; $("stateText").textContent = "ALARM";
    $("stateSub").textContent = !d.has_buzzer ? "Kantuk terdeteksi, LED merah berkedip" : (muted ? "Kantuk terdeteksi (buzzer dimatikan)" : "Kantuk terdeteksi, buzzer berbunyi");
  } else if (d.kantuk >= thr) {
    st.className = "state s-warn"; $("stateText").textContent = "KANTUK";
    $("stateSub").textContent = "Mata tertutup, alarm berbunyi setelah " + (dur/1000).toFixed(1).replace(".", ",") + " s";
  } else {
    st.className = "state s-ok"; $("stateText").textContent = "FOKUS";
    $("stateSub").textContent = "Pengemudi terlihat waspada";
  }

  $("cls").textContent = d.cls_ms; $("dsp").textContent = d.dsp_ms;
  $("fps").textContent = d.fps.toFixed(1).replace(".", ",");
  $("bri").textContent = d.brightness; $("frm").textContent = d.frames;
  $("up").textContent = fmtUp(d.uptime_s);
  $("mute").hidden = !d.has_buzzer;
  $("mute").textContent = muted ? "Nyalakan buzzer" : "Matikan buzzer";
  $("mute").className = muted ? "muted" : "";

  const now = Date.now();
  hist.push([now, d.kantuk]);
  while (hist.length && now - hist[0][0] > 60000) hist.shift();
  drawChart();
}

function drawChart(){
  const c = $("chart"), r = window.devicePixelRatio || 1;
  const w = c.clientWidth, h = c.clientHeight;
  if (c.width !== w * r) { c.width = w * r; c.height = h * r; }
  const g = c.getContext("2d"); g.setTransform(r,0,0,r,0,0); g.clearRect(0,0,w,h);
  const y = v => h - 4 - v * (h - 8), now = Date.now(), x = t => w - (now - t) / 60000 * w;
  g.strokeStyle = "#26313a"; g.lineWidth = 1;
  [0, .5, 1].forEach(v => { g.beginPath(); g.moveTo(0, y(v)); g.lineTo(w, y(v)); g.stroke(); });
  g.strokeStyle = "#ef4a4a"; g.setLineDash([4,4]);
  g.beginPath(); g.moveTo(0, y(thr)); g.lineTo(w, y(thr)); g.stroke(); g.setLineDash([]);
  if (hist.length < 2) return;
  g.beginPath(); hist.forEach((p,i) => i ? g.lineTo(x(p[0]), y(p[1])) : g.moveTo(x(p[0]), y(p[1])));
  g.strokeStyle = "#f2b134"; g.lineWidth = 2; g.stroke();
  g.lineTo(x(hist[hist.length-1][0]), h); g.lineTo(x(hist[0][0]), h); g.closePath();
  g.fillStyle = "rgba(242,177,52,.15)"; g.fill();
}

function setConn(ok){
  $("dot").className = ok ? "dot on" : "dot";
  $("conn").textContent = ok ? "Terhubung" : "Terputus, mencoba lagi...";
}

async function pollStatus(){
  try {
    const r = await fetch("/status", {cache: "no-store"});
    render(await r.json()); lastOk = Date.now(); setConn(true);
  } catch (e) { setConn(false); }
  setTimeout(pollStatus, 300);
}

function nextFrame(){
  if (recording) { setTimeout(nextFrame, 500); return; }   // the test loop updates the image
  const img = $("cam");
  const t0 = Date.now();
  img.onload = () => { $("camTag").textContent = "kamera"; setTimeout(nextFrame, Math.max(0, 150 - (Date.now() - t0))); };
  img.onerror = () => { $("camTag").textContent = "menunggu gambar"; setTimeout(nextFrame, 1000); };
  img.src = "/jpg?t=" + t0;
}

$("mute").onclick = async () => {
  try { const r = await fetch("/mute?on=" + (muted ? 0 : 1)); render(await r.json()); } catch (e) {}
};
window.addEventListener("resize", drawChart);

/* ---------------- Live test recording ---------------- */
let recording = false, stopReq = false, audio = null, wake = null, lastUrl = null;
let samples = [], segs = [];
const TRANS_MS = 1000;   // first second of each segment = transition, not scored

const sleep = ms => new Promise(r => setTimeout(r, ms));
const clean = t => String(t).trim().replace(/[^A-Za-z0-9-]+/g, "-").replace(/^-+|-+$/g, "") || "x";
const pctOrDash = (a, b) => b ? Math.round(100 * a / b) + "%" : "-";

function beep(freq, ms){
  try {
    if (!audio) audio = new (window.AudioContext || window.webkitAudioContext)();
    const o = audio.createOscillator(), g = audio.createGain();
    o.frequency.value = freq; o.connect(g); g.connect(audio.destination);
    g.gain.value = 0.25; o.start(); o.stop(audio.currentTime + ms / 1000);
  } catch (e) {}
}

/* IndexedDB: keeps the recorded data if the page is reloaded */
let db = null;
function idbOpen(){
  return new Promise(res => {
    try {
      const r = indexedDB.open("uji_kantuk", 1);
      r.onupgradeneeded = () => {
        r.result.createObjectStore("samples", {keyPath: "no"});
        r.result.createObjectStore("segs", {keyPath: "id"});
      };
      r.onsuccess = () => res(r.result);
      r.onerror = () => res(null);
    } catch (e) { res(null); }
  });
}
function idbPut(store, v){ try { if (db) db.transaction(store, "readwrite").objectStore(store).put(v); } catch (e) {} }
function idbAll(store){
  return new Promise(res => {
    try { const r = db.transaction(store).objectStore(store).getAll(); r.onsuccess = () => res(r.result || []); r.onerror = () => res([]); }
    catch (e) { res([]); }
  });
}
function idbClear(){ try { if (db) { db.transaction("samples", "readwrite").objectStore("samples").clear(); db.transaction("segs", "readwrite").objectStore("segs").clear(); } } catch (e) {} }

function meta(){
  return { subjek: clean($("subj").value), kondisi: $("cond").value, kacamata: $("glass").value,
           jarak_cm: $("dist").value || "", durasi_s: +$("segdur").value };
}

function setInfo(text, cls){ const el = $("recInfo"); el.textContent = text; el.className = "recinfo" + (cls ? " " + cls : ""); }
function setButtons(){
  $("recOpen").disabled = $("recClosed").disabled = recording;
  $("dlZip").disabled = $("dlCsv").disabled = $("clear").disabled = recording || !samples.length;
  $("recStop").hidden = !recording;
}

async function record(label){
  if (recording) return;
  const m = meta();
  recording = true; stopReq = false; setButtons();
  try { if (navigator.wakeLock) wake = await navigator.wakeLock.request("screen"); } catch (e) {}
  const seg = Object.assign({ id: (segs.length ? segs[segs.length - 1].id : 0) + 1, label,
                              mulai: new Date().toISOString(), n: 0, n_uji: 0, benar: 0,
                              alarm: 0, alarm_ms: "" }, m);
  for (let c = 3; c > 0 && !stopReq; c--) {
    setInfo("Bersiap (" + (label === "kantuk" ? "TUTUP mata" : "BUKA mata") + ")... " + c, "wait");
    beep(880, 120); await sleep(1000);
  }
  if (!stopReq) beep(1320, 500);
  seg.mulai = new Date().toISOString();
  const t0 = Date.now(), end = t0 + m.durasi_s * 1000;
  let lastFrame = -1;
  while (!stopReq && Date.now() < end) {
    const tq = Date.now();
    try {
      const r = await fetch("/sample", {cache: "no-store"});
      if (r.ok) {
        const f = +r.headers.get("X-Frame");
        const blob = await r.blob();
        if (f !== lastFrame && Date.now() >= t0) {
          lastFrame = f;
          const fokus = +r.headers.get("X-Fokus"), kantuk = +r.headers.get("X-Kantuk");
          const pred = kantuk > fokus ? "kantuk" : "fokus";
          const t_rel = Date.now() - t0, trans = t_rel < TRANS_MS ? 1 : 0;
          const alarm = +r.headers.get("X-Alarm");
          const no = (samples.length ? samples[samples.length - 1].no : 0) + 1;
          const s = Object.assign({}, m, {
            no, waktu: new Date().toISOString(), segmen: seg.id, label_benar: label, t_rel_ms: t_rel, transisi: trans,
            frame_id: f, t_device_ms: +r.headers.get("X-T-Ms"), fokus, kantuk, prediksi: pred,
            benar: pred === label ? 1 : 0, alarm, drowsy_ms: +r.headers.get("X-Drowsy-Ms"),
            cls_ms: +r.headers.get("X-Cls-Ms"), dsp_ms: +r.headers.get("X-Dsp-Ms"),
            brightness: +r.headers.get("X-Brightness"), blob });
          s.file = "images/" + label + "/" + s.subjek + "_" + clean(s.kondisi) + "_seg" + String(seg.id).padStart(3, "0") + "_" + String(no).padStart(5, "0") + ".jpg";
          samples.push(s); idbPut("samples", s);
          seg.n++;
          if (!trans) { seg.n_uji++; seg.benar += s.benar; }
          if (alarm && !seg.alarm) { seg.alarm = 1; seg.alarm_ms = t_rel; }
          if (lastUrl) URL.revokeObjectURL(lastUrl);
          lastUrl = URL.createObjectURL(blob); $("cam").src = lastUrl;
          setInfo("MEREKAM " + (label === "kantuk" ? "mata tertutup" : "mata terbuka") + " · " +
                  Math.max(0, Math.ceil((end - Date.now()) / 1000)) + " s · " + seg.n + " frame · benar " +
                  pctOrDash(seg.benar, seg.n_uji), "on");
        }
      }
    } catch (e) {}
    await sleep(Math.max(0, 120 - (Date.now() - tq)));
  }
  beep(1320, 150); setTimeout(() => beep(1320, 150), 250);
  seg.selesai = new Date().toISOString();
  segs.push(seg); idbPut("segs", seg);
  recording = false; stopReq = false;
  try { if (wake) { await wake.release(); wake = null; } } catch (e) {}
  setInfo("Segmen " + seg.id + " selesai: " + seg.n + " frame, benar " + pctOrDash(seg.benar, seg.n_uji) +
          (label === "kantuk" ? (seg.alarm ? ", alarm setelah " + (seg.alarm_ms / 1000).toFixed(1) + " s" : ", alarm TIDAK muncul")
                              : (seg.alarm ? ", ALARM PALSU" : "")));
  setButtons(); renderStats();
}

function renderStats(){
  const t = samples.filter(s => !s.transisi);
  const c = {ff: 0, fk: 0, kf: 0, kk: 0};
  t.forEach(s => c[(s.label_benar === "fokus" ? "f" : "k") + (s.prediksi === "fokus" ? "f" : "k")]++);
  const ok = c.ff + c.kk;
  $("tN").textContent = t.length; $("tAcc").textContent = pctOrDash(ok, t.length); $("tSeg").textContent = segs.length;
  $("tAccF").textContent = pctOrDash(c.ff, c.ff + c.fk); $("tAccK").textContent = pctOrDash(c.kk, c.kf + c.kk);
  $("cFF").textContent = c.ff; $("cFK").textContent = c.fk; $("cKF").textContent = c.kf; $("cKK").textContent = c.kk;
  const sk = segs.filter(s => s.label === "kantuk" && s.durasi_s * 1000 > 1500 + TRANS_MS);
  const sf = segs.filter(s => s.label === "fokus");
  $("tAlarm").textContent = (sk.length ? sk.filter(s => s.alarm).length + "/" + sk.length : "-") + " · " +
                            (sf.length ? sf.filter(s => s.alarm).length + "/" + sf.length : "-");
  const g = {};
  t.forEach(s => { const k = s.subjek + "|" + s.kondisi + "|" + s.kacamata;
    (g[k] = g[k] || {n: 0, ok: 0, ms: 0}); g[k].n++; g[k].ok += s.benar; g[k].ms += s.cls_ms; });
  let h = "<tr><th>Subjek</th><th>Cahaya</th><th>Kacamata</th><th>Frame</th><th>Akurasi</th><th>ms</th></tr>";
  Object.keys(g).sort().forEach(k => { const [a, b, d] = k.split("|"), v = g[k];
    h += "<tr><td>" + a + "</td><td>" + b + "</td><td>" + d + "</td><td>" + v.n + "</td><td>" + pctOrDash(v.ok, v.n) + "</td><td>" + Math.round(v.ms / v.n) + "</td></tr>"; });
  $("tGroup").innerHTML = h;
  h = "<tr><th>#</th><th>Subjek</th><th>Label</th><th>Frame</th><th>Benar</th><th>Alarm</th></tr>";
  segs.slice(-8).reverse().forEach(s => {
    h += "<tr><td>" + s.id + "</td><td>" + s.subjek + " · " + s.kondisi + "</td><td>" + s.label + "</td><td>" + s.n +
         "</td><td>" + pctOrDash(s.benar, s.n_uji) + "</td><td>" + (s.alarm ? (s.label === "kantuk" ? (s.alarm_ms / 1000).toFixed(1) + " s" : "palsu") : "-") + "</td></tr>"; });
  $("tSegs").innerHTML = h;
  const mb = samples.reduce((a, s) => a + (s.blob ? s.blob.size : 0), 0) / 1048576;
  $("store").textContent = "Tersimpan di browser ini: " + samples.length + " frame, " + segs.length + " segmen (" + mb.toFixed(1) + " MB). Unduh ZIP setelah tiap subjek.";
  setButtons();
}

/* CSV and ZIP (no external libraries: the page runs without internet) */
const COLS = ["no","waktu","subjek","kondisi","kacamata","jarak_cm","segmen","label_benar","t_rel_ms","transisi",
              "frame_id","t_device_ms","fokus","kantuk","prediksi","benar","alarm","drowsy_ms","cls_ms","dsp_ms","brightness","file"];
const SCOLS = ["id","subjek","kondisi","kacamata","jarak_cm","label","durasi_s","mulai","selesai","n","n_uji","benar","alarm","alarm_ms"];
const csv = (rows, cols) => cols.join(",") + "\n" + rows.map(r => cols.map(k => {
  const v = r[k] === undefined ? "" : String(r[k]); return /[",\n]/.test(v) ? '"' + v.replace(/"/g, '""') + '"' : v; }).join(",")).join("\n") + "\n";

const CRC = (() => { const t = new Uint32Array(256); for (let n = 0; n < 256; n++) { let c = n;
  for (let k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; t[n] = c >>> 0; } return t; })();
function crc32(u8){ let c = 0xFFFFFFFF; for (let i = 0; i < u8.length; i++) c = CRC[(c ^ u8[i]) & 255] ^ (c >>> 8); return (c ^ 0xFFFFFFFF) >>> 0; }

async function makeZip(files){
  const enc = new TextEncoder(), parts = [], cdir = [];
  const d = new Date(), dt = ((d.getHours() << 11) | (d.getMinutes() << 5) | (d.getSeconds() >> 1)),
        dd = (((d.getFullYear() - 1980) << 9) | ((d.getMonth() + 1) << 5) | d.getDate());
  let off = 0;
  for (const f of files) {
    const name = enc.encode(f.name);
    const data = f.data instanceof Uint8Array ? f.data : new Uint8Array(await f.data.arrayBuffer());
    const crc = crc32(data);
    const lh = new DataView(new ArrayBuffer(30));
    lh.setUint32(0, 0x04034b50, true); lh.setUint16(4, 20, true); lh.setUint16(6, 0x0800, true);
    lh.setUint16(8, 0, true); lh.setUint16(10, dt, true); lh.setUint16(12, dd, true);
    lh.setUint32(14, crc, true); lh.setUint32(18, data.length, true); lh.setUint32(22, data.length, true);
    lh.setUint16(26, name.length, true); lh.setUint16(28, 0, true);
    parts.push(lh.buffer, name, data);
    const ch = new DataView(new ArrayBuffer(46));
    ch.setUint32(0, 0x02014b50, true); ch.setUint16(4, 20, true); ch.setUint16(6, 20, true); ch.setUint16(8, 0x0800, true);
    ch.setUint16(10, 0, true); ch.setUint16(12, dt, true); ch.setUint16(14, dd, true); ch.setUint32(16, crc, true);
    ch.setUint32(20, data.length, true); ch.setUint32(24, data.length, true); ch.setUint16(28, name.length, true);
    ch.setUint32(42, off, true);
    cdir.push(ch.buffer, name);
    off += 30 + name.length + data.length;
  }
  const cdSize = cdir.reduce((a, b) => a + b.byteLength, 0);
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true); end.setUint16(8, files.length, true); end.setUint16(10, files.length, true);
  end.setUint32(12, cdSize, true); end.setUint32(16, off, true);
  return new Blob(parts.concat(cdir, [end.buffer]), {type: "application/zip"});
}

function save(blob, name){
  const a = document.createElement("a"); a.href = URL.createObjectURL(blob); a.download = name;
  document.body.appendChild(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 10000);
}
const stamp = () => { const d = new Date(), p = n => String(n).padStart(2, "0");
  return d.getFullYear() + p(d.getMonth() + 1) + p(d.getDate()) + "-" + p(d.getHours()) + p(d.getMinutes()); };

const README = "Data uji langsung pendeteksi kantuk ESP32-S3\n" +
 "data.csv   : satu baris per frame yang diklasifikasi.\n" +
 "  label_benar = label sebenarnya (tombol rekam), prediksi = kelas dengan skor tertinggi,\n" +
 "  benar = 1 jika prediksi sama dengan label_benar, transisi = 1 untuk frame di 1 detik pertama segmen\n" +
 "  (tidak dihitung di ringkasan), alarm = 1 jika alarm aktif (kantuk >= 0,70 selama 1,5 s),\n" +
 "  t_rel_ms = waktu sejak awal segmen, cls_ms = waktu inferensi, brightness = kecerahan rata-rata (0-255).\n" +
 "segmen.csv : satu baris per segmen rekam (n = frame, n_uji = frame setelah transisi, alarm_ms = waktu alarm pertama).\n" +
 "images/<label>/ : gambar JPEG 320x240 dari kamera, dikelompokkan menurut label sebenarnya.\n";

async function downloadZip(){
  $("dlZip").disabled = true; setInfo("Menyiapkan ZIP...", "wait");
  try {
    const files = [{name: "data.csv", data: new TextEncoder().encode(csv(samples, COLS))},
                   {name: "segmen.csv", data: new TextEncoder().encode(csv(segs, SCOLS))},
                   {name: "README.txt", data: new TextEncoder().encode(README)}];
    samples.forEach(s => { if (s.blob) files.push({name: s.file, data: s.blob}); });
    save(await makeZip(files), "uji_kantuk_" + stamp() + ".zip");
    setInfo("ZIP diunduh (" + samples.length + " gambar)");
  } catch (e) { setInfo("Gagal membuat ZIP: " + e); }
  setButtons();
}

let clearArmed = 0;
$("clear").onclick = () => {
  if (Date.now() - clearArmed > 3000) { clearArmed = Date.now(); $("clear").textContent = "Yakin? Klik lagi"; 
    setTimeout(() => { $("clear").textContent = "Hapus data"; }, 3000); return; }
  samples = []; segs = []; idbClear(); $("clear").textContent = "Hapus data"; setInfo("Data dihapus"); renderStats();
};
$("recOpen").onclick = () => record("fokus");
$("recClosed").onclick = () => record("kantuk");
$("recStop").onclick = () => { stopReq = true; };
$("dlZip").onclick = downloadZip;
$("dlCsv").onclick = () => { save(new Blob([csv(samples, COLS)], {type: "text/csv"}), "uji_kantuk_" + stamp() + ".csv"); };

(async () => {
  db = await idbOpen();
  if (db) { samples = (await idbAll("samples")).sort((a, b) => a.no - b.no); segs = (await idbAll("segs")).sort((a, b) => a.id - b.id); }
  if (samples.length) { const l = samples[samples.length - 1]; $("subj").value = l.subjek; }
  renderStats();
})();

pollStatus();
nextFrame();
</script>
</body>
</html>
)rawliteral";
