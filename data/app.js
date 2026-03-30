function $(id){ return document.getElementById(id); }
function clamp(n,min,max){ return Math.max(min, Math.min(max, n)); }

const ch1 = $('ch1');
const ch2 = $('ch2');
const lvl1Txt = $('lvl1Txt');
const lvl2Txt = $('lvl2Txt');
const ledDot = $('ledDot');
const ledTxt = $('ledTxt');
const uiMode = $('uiMode');
const uiIP = $('uiIP');
const uiSrc = $('uiSrc');
const uiErr = $('uiErr');
const uiRSSI = $('uiRSSI');
const resetWifiBtn = $('resetWifiBtn');
const sbDot = $('sbDot');
const sbColor = $('sbColor');
const sbBlink = $('sbBlink');
const sbLevel = $('sbLevel');
const sbSpeed = $('sbSpeed');
const sbSpeedTxt = $('sbSpeedTxt');
const invertBtn = $('invertBtn');
const starsBtn = $('starsBtn');
const musicBtn = $('musicBtn');
const musicState = $('musicState');
const vol = $('vol');
const volTxt = $('volTxt');

function setDot(el, color, pulse=false, blink=false){
  el.className = 'dot ' + color + (pulse ? ' pulse' : '') + (blink ? ' blinkSoft' : '');
}

let themeInv = (localStorage.getItem('themeInvMono') ?? '1') === '1';
let starsOn  = (localStorage.getItem('starsOnMono')  ?? '1') === '1';
let musicEnabled = false;
let musicVol = clamp(parseInt(localStorage.getItem('musicVolMono') ?? '55', 10) || 55, 0, 100);

function applyTheme(){
  document.body.classList.toggle('inv', themeInv);
  localStorage.setItem('themeInvMono', themeInv ? '1' : '0');
  invertBtn.textContent = themeInv ? 'Light mode' : 'Dark mode';
}
function applyStars(){
  const c = $('starCanvas');
  c.style.display = starsOn ? 'block' : 'none';
  localStorage.setItem('starsOnMono', starsOn ? '1' : '0');
  starsBtn.textContent = starsOn ? 'Stars: On' : 'Stars: Off';
}

invertBtn.addEventListener('click', ()=>{ themeInv = !themeInv; applyTheme(); redrawStarsOnce(); });
starsBtn.addEventListener('click', ()=>{ starsOn = !starsOn; applyStars(); });
applyTheme();
applyStars();

const starCanvas = $('starCanvas');
const sctx = starCanvas.getContext('2d', {alpha:true});
let cw = 0, ch = 0, dpr = 1;
let stars = [];

function currentStarColor(){
  return document.body.classList.contains('inv')
    ? 'rgba(235,210,160,0.95)'
    : 'rgba(0,0,0,0.72)';
}
function resizeStars(){
  dpr = Math.max(1, Math.min(2, window.devicePixelRatio || 1));
  cw = Math.max(1, Math.floor(window.innerWidth));
  ch = Math.max(1, Math.floor(window.innerHeight));
  starCanvas.width = Math.floor(cw * dpr);
  starCanvas.height = Math.floor(ch * dpr);
  starCanvas.style.width = cw + 'px';
  starCanvas.style.height = ch + 'px';
  sctx.setTransform(dpr,0,0,dpr,0,0);
  initStars();
}
function initStars(){
  const count = Math.max(70, Math.floor((cw * ch) / 8000));
  stars = Array.from({length: count}, () => ({
    x: Math.random() * cw,
    y: Math.random() * ch,
    z: 0.25 + Math.random() * 1.25,
    len: 4 + Math.random() * 16,
    width: 0.6 + Math.random() * 1.4
  }));
}
function drawStars(dt){
  sctx.clearRect(0,0,cw,ch);
  const col = currentStarColor();
  for(const s of stars){
    s.x -= (45 + s.z * 160) * dt;
    if(s.x < -30){
      s.x = cw + 30 + Math.random() * 80;
      s.y = Math.random() * ch;
    }
    sctx.globalAlpha = 0.18 + (s.z * 0.34);
    sctx.strokeStyle = col;
    sctx.lineWidth = s.width;
    sctx.beginPath();
    sctx.moveTo(s.x, s.y);
    sctx.lineTo(s.x + s.len, s.y);
    sctx.stroke();
  }
  sctx.globalAlpha = 1;
}
function redrawStarsOnce(){ if(starsOn) drawStars(0.016); }
window.addEventListener('resize', resizeStars, {passive:true});
resizeStars();
let lastTs = performance.now();
function starLoop(ts){
  const dt = Math.min(0.05, (ts - lastTs) / 1000);
  lastTs = ts;
  if(starsOn) drawStars(dt);
  requestAnimationFrame(starLoop);
}
requestAnimationFrame(starLoop);

const bg = new Audio('/bg.mp3');
bg.loop = true;
bg.preload = 'none';
function renderMusicUi(){
  musicBtn.textContent = musicEnabled ? 'Stop music' : 'Start music';
  musicState.textContent = musicEnabled ? 'playing' : 'stopped';
  vol.value = String(musicVol);
  volTxt.textContent = String(musicVol);
}
function applyAudio(){
  bg.volume = musicVol / 100;
  localStorage.setItem('musicVolMono', String(musicVol));
  if(musicEnabled){
    const p = bg.play();
    if(p && p.catch) p.catch(()=>{ musicEnabled = false; renderMusicUi(); });
  }else{
    try{ bg.pause(); }catch(e){}
  }
}
musicBtn.addEventListener('click', ()=>{
  musicEnabled = !musicEnabled;
  renderMusicUi();
  applyAudio();
});
vol.addEventListener('input', ()=>{
  musicVol = clamp(parseInt(vol.value || '55', 10), 0, 100);
  renderMusicUi();
  bg.volume = musicVol / 100;
  localStorage.setItem('musicVolMono', String(musicVol));
});
renderMusicUi();

let ws = null;
let userBusyUntil = 0;
let localIndicatorUntil = 0;

function wsSend(obj){
  try{
    if(ws && ws.readyState === 1) ws.send(JSON.stringify(obj));
  }catch(e){}
}
function wsConnect(){
  const proto = location.protocol === 'https:' ? 'wss' : 'ws';
  ws = new WebSocket(`${proto}://${location.host}/ws`);
  ws.onopen = ()=> wsSend({cmd:'ping'});
  ws.onclose = ()=> setTimeout(wsConnect, 900);
  ws.onmessage = (ev)=>{
    let msg = null;
    try{ msg = JSON.parse(ev.data); }catch(e){ return; }
    if(msg && msg.type === 'state') applyState(msg);
  };
}

function setChannel(which, val){
  val = clamp(parseInt(val || '0', 10), 0, 100);
  userBusyUntil = Date.now() + 700;
  if(which === 1){
    ch1.value = String(val);
    lvl1Txt.textContent = String(val);
  }else{
    ch2.value = String(val);
    lvl2Txt.textContent = String(val);
  }
  wsSend({cmd:'set', ch:which, pct:val});
}
ch1.addEventListener('input', ()=> setChannel(1, ch1.value));
ch2.addEventListener('input', ()=> setChannel(2, ch2.value));
document.querySelectorAll('button[data-set]').forEach(btn => {
  btn.addEventListener('click', ()=>{
    const which = btn.getAttribute('data-set') === 'ch1' ? 1 : 2;
    const val = parseInt(btn.getAttribute('data-val') || '0', 10);
    setChannel(which, val);
  });
});

function sendLedSandbox(){
  localIndicatorUntil = Date.now() + 1200;
  wsSend({
    cmd:'ledtest',
    mode: sbColor.value,
    level: sbLevel.value,
    blink: sbBlink.checked ? 1 : 0,
    blinkMs: clamp(parseInt(sbSpeed.value || '450', 10), 80, 2000)
  });
  setDot(sbDot, sbColor.value, false, sbBlink.checked && sbColor.value !== 'off');
}
sbColor.addEventListener('change', sendLedSandbox);
sbBlink.addEventListener('change', sendLedSandbox);
sbLevel.addEventListener('change', sendLedSandbox);
sbSpeed.addEventListener('input', ()=>{
  sbSpeedTxt.textContent = String(sbSpeed.value);
  sendLedSandbox();
});

resetWifiBtn.addEventListener('click', ()=>{ fetch('/api/resetwifi', {method:'POST'}).catch(()=>{}); });

function applyState(st){
  uiMode.textContent = st.mode || '...';
  uiIP.textContent = st.ip || '...';
  uiSrc.textContent = st.source || '...';
  uiErr.textContent = st.error ? `${st.error.name || 'error'}${st.error.code ? ` (${st.error.code})` : ''}` : 'none';
  uiRSSI.textContent = (typeof st.rssi === 'number') ? `${st.rssi} dBm` : '...';

  const ledColor = st.led?.color || 'off';
  const ledBlink = !!st.led?.blink;
  const ledPattern = st.led?.pattern || 'solid';
  setDot(ledDot, ledColor, ledPattern === 'tx', ledBlink);
  ledTxt.textContent = `${ledColor}${ledBlink ? ' blink' : ''}`;

  if(Date.now() > localIndicatorUntil){
    setDot(sbDot, ledColor, false, ledBlink);
    const ledMode = st.led?.mode || 'off';
    if(['off','red','green','blue'].includes(ledMode)) sbColor.value = ledMode;
    sbBlink.checked = !!st.led?.manualBlink;
    sbLevel.value = st.led?.manualLevel || 'high';
    const ms = clamp(parseInt(st.led?.manualBlinkMs ?? 450, 10), 80, 2000);
    sbSpeed.value = String(ms);
    sbSpeedTxt.textContent = String(ms);
  }

  if(Date.now() > userBusyUntil){
    const p1 = clamp(parseInt(st.ch1?.pct ?? 0, 10), 0, 100);
    const p2 = clamp(parseInt(st.ch2?.pct ?? 0, 10), 0, 100);
    ch1.value = String(p1);
    ch2.value = String(p2);
    lvl1Txt.textContent = String(p1);
    lvl2Txt.textContent = String(p2);
  }
}

fetch('/api/state', {cache:'no-store'}).then(r=>r.json()).then(applyState).catch(()=>{});
wsConnect();
