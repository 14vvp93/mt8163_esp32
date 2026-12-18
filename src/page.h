#pragma once
static const char PAGE[] PROGMEM=R"HTML(
<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Mazda CAN Sniffer</title>
<style>
:root{color-scheme:dark;background:#101316;color:#e8eaed;font:15px system-ui}*{box-sizing:border-box}body{margin:0 auto;padding:24px;max-width:1100px}h1{font-size:22px;margin:0 0 6px}small{color:#9ba3ad}header{display:flex;justify-content:space-between;align-items:center;gap:12px;flex-wrap:wrap}.tag{color:#8bd7ac;background:#163228;border:1px solid #24563d;padding:7px 10px;border-radius:6px}.controls{display:flex;gap:8px;flex-wrap:wrap;margin:24px 0 12px}button,a,input{font:inherit;border:1px solid #414852;background:#1b2026;color:#e8eaed;border-radius:6px;padding:10px 12px}button,a{cursor:pointer;text-decoration:none}button.active{background:#235138;border-color:#52956b}input{flex:1;min-width:130px}#stats{line-height:1.7;color:#aab3be;margin-bottom:15px}.wrap{overflow:auto;border:1px solid #303640;border-radius:6px}table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums;font-family:ui-monospace,monospace}th,td{padding:11px 10px;text-align:left;white-space:nowrap;border-bottom:1px solid #292f36}th{color:#aab3be;background:#1b2026;position:sticky;top:0}td span{display:inline-block;margin-right:5px;min-width:21px}.changed{background:#624c18;color:#ffe39b;border-radius:3px}#message{min-height:20px;color:#e6b96b;margin:8px 0}footer{margin-top:14px;color:#8b95a1;font-size:12px}@media(max-width:600px){body{padding:12px}th,td{padding:8px 6px}}
</style></head><body>
<header><div><h1>Mazda CAN Sniffer</h1><small>ESP32-S3 · Mazda 3 BK</small></div><span class="tag">Listen only</span></header>
<div class="controls"><button data-rate="125">MS-CAN · 125k</button><button data-rate="500">HS-CAN · 500k</button><button data-rate="0">Stop</button><a href="/api/csv">Export CSV</a><input id="filter" placeholder="Filter CAN ID" autocomplete="off"></div>
<div id="message">Select the rate for the physically connected bus.</div><div id="stats">Waiting for device…</div>
<div class="wrap"><table><thead><tr><th>ID</th><th>DLC</th><th>Data (HEX)</th><th>Count</th><th>Hz*</th></tr></thead><tbody id="rows"></tbody></table></div>
<footer>* Frequency estimated from the last receive interval. CSV retains the latest 1024 frames; older frames are overwritten. Changing to a new active mode clears the session. Receive timestamps are software timestamps.</footer>
<script>
let state=null,busy=false;
const $=id=>document.getElementById(id);
document.querySelectorAll('[data-rate]').forEach(b=>b.onclick=async()=>{try{const r=await fetch('/api/mode?rate='+b.dataset.rate,{method:'POST'});if(!r.ok)throw Error();$('message').textContent='Mode requested. Check physical connection before changing buses.';}catch(e){$('message').textContent='Mode request failed.'}});
function render(){
 if(!state)return;
 const q=$('filter').value.trim().toUpperCase();
 const body=$('rows');body.replaceChildren();
 for(const r of state.rows.filter(r=>r.id.toString(16).toUpperCase().includes(q)).sort((a,b)=>a.id-b.id||a.flags-b.flags)){
  const tr=document.createElement('tr');
  const cell=t=>{const td=document.createElement('td');td.textContent=t;tr.append(td);return td};
  cell(r.id.toString(16).toUpperCase().padStart(r.flags&1?8:3,'0')+(r.flags&2?' RTR':''));
  cell(r.dlc);
  const d=cell('');
  for(let j=0;j<r.data.length/2;j++){const s=document.createElement('span');s.textContent=r.data.slice(j*2,j*2+2);if(r.changed&(1<<j))s.className='changed';d.append(s)}
  cell(r.count);cell(r.period?(1000000/r.period).toFixed(1):'—');body.append(tr);
 }
 $('stats').textContent=(state.active?state.active+' kbit/s':'Stopped')+' · '+state.received+' frames · '+state.rows.length+' IDs · log '+state.logged+'/1024 · overwritten '+state.overwritten+' · untracked '+state.untracked+' · RX missed '+state.missed+' · overrun '+state.overrun+' · bus errors '+state.busErrors;
 document.querySelectorAll('[data-rate]').forEach(b=>b.classList.toggle('active',+b.dataset.rate===state.active));
 if(state.error)$('message').textContent='CAN driver error '+state.error+'; stop and retry.';
 if(state.active!==state.requested&&!state.error)$('message').textContent='Changing mode…';
}
$('filter').oninput=render;
async function poll(){if(busy)return;busy=true;try{const r=await fetch('/api/status',{cache:'no-store'});if(!r.ok)throw Error();state=await r.json();render()}catch(e){$('message').textContent='Connection unavailable; retrying…'}finally{busy=false}}
poll();setInterval(poll,750);
</script></body></html>
)HTML";
