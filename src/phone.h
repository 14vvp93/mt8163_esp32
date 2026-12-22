#pragma once
static const char PHONE_PAGE[] PROGMEM=R"HTML(<!doctype html>
<html lang="uk"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mazda • CAN</title>
<style>
:root{color-scheme:dark;font:15px system-ui;background:#101318;color:#edf2f7}
*{box-sizing:border-box}body{max-width:780px;margin:auto;padding:16px}
header,.row{display:flex;align-items:center;gap:8px;justify-content:space-between}
header{margin:6px 0 20px}strong{font-size:21px}small,a{color:#a0b3c9}
section{background:#1c222b;border-radius:12px;padding:14px;margin:12px 0}
button,input,select{background:#303b49;color:inherit;font:inherit;border:0;border-radius:7px;padding:11px;min-width:0;max-width:100%}
button{font-weight:600}button:disabled{opacity:.42}input,select{flex:1;width:80px}
#start{background:#107764}#stop{background:#ab3343}#clear{color:#ffa8ae}
#state{color:#59dec4;margin-bottom:12px}#warning,#notice{color:#ffbf75;overflow-wrap:anywhere}
b{display:block;font-size:21px;font-variant-numeric:tabular-nums}
p{margin:10px 0;line-height:1.45}table{width:100%;font:13px monospace;border-collapse:collapse;text-align:left;white-space:nowrap}
td,th{padding:9px 3px;border-bottom:1px solid #29333f}th{color:#9aaec3}td:first-child{color:#64dfcb}
td:last-child,th:last-child{text-align:right}.scroll{overflow:auto;max-height:55vh}
label{display:block;margin-bottom:8px}
</style>
<header><strong>Mazda 3 BK</strong><a href="/monitor" target="_blank">Монітор ID ↗</a></header>
<section>
<div id="state">З’єднання…</div>
<div class="row"><select id="rate"><option value="125">MS · 125 кбіт/с</option><option value="500">HS · 500 кбіт/с</option></select>
<button id="start" disabled>Старт</button><button id="stop" disabled>Стоп</button></div>
<p class="row"><select id="profile"><option value="0">MS · 75%</option><option value="1">MS · 80%</option><option value="2">MS · 87,5%</option></select><small id="diag">msdiag-1</small></p>
<p class="row"><span><small>На телефоні</small><b id="saved">0</b></span><span><small>Пропуски</small><b id="lost">0</b></span><span><small>Кадрів/с</small><b id="fps">0</b></span></p>
<small id="errors"></small><div id="warning"></div><div id="notice"></div>
<p class="row"><input id="label" placeholder="Напр. відкрив двері" maxlength="64"><button id="mark" disabled>Мітка</button></p>
<small>Тримай вкладку відкритою й екран увімкненим. Перед зміною шини зупини запис і вимкни запалювання.</small>
</section>
<section>
<label for="sessions">Записи цього браузера</label>
<select style="width:100%" id="sessions"></select>
<p class="row"><select id="part"></select><button id="save" disabled>CSV ↓</button><button id="clear" disabled>Видалити</button></p>
<small id="info">До 50 000 кадрів у файлі. Збережи CSV до очищення даних браузера.</small>
</section>
<div class="row"><strong>Останні кадри</strong><input id="idFilter" placeholder="ID hex" style="max-width:115px"></div>
<div class="scroll"><table><thead><tr><th>ID</th><th>DLC</th><th>Дані HEX</th><th>№</th></tr></thead><tbody id="rows"></tbody></table></div>
<script>
'use strict';
const $=id=>document.getElementById(id), H=44, S=22, PAGE=50000;
let db, live=0, active=0, connected=false, busy=false, exporting=false;
let sessions=new Map(), recent=[], previous=0, lastTime=0, lastDraw=0;
const done=t=>new Promise((ok,no)=>{t.oncomplete=ok;t.onabort=()=>no(t.error||Error('Сховище недоступне'))});
const result=r=>new Promise((ok,no)=>{r.onsuccess=()=>ok(r.result);r.onerror=()=>no(r.error)});
const range=id=>IDBKeyRange.bound([id,0],[id,Number.MAX_SAFE_INTEGER]);
function parse(buf){
 if(buf.byteLength<H||(buf.byteLength-H)%S)throw Error('Неповний пакет');
 const v=new DataView(buf), u=i=>v.getUint32(i,true), wide=i=>u(i)+4294967296*u(i+4);
 const first=wide(28), total=wide(36), count=(buf.byteLength-H)/S;
 if(count!==Math.min(512,total-first))throw Error('Помилка розміру');
 return {id:u(0),rate:u(4),active:u(8),err:u(12),miss:u(16),over:u(20),bus:u(24),first,total,count};
}
const hex=n=>n.toString(16).toUpperCase();
function frame(buf,i){
 const v=new DataView(buf,H+i*S,S),flags=v.getUint8(12),dlc=v.getUint8(13);
 let data='';
 if(!(flags&2))for(let j=0;j<dlc;j++)data+=hex(v.getUint8(14+j)).padStart(2,'0');
 return [v.getUint32(0,true)+4294967296*v.getUint32(4,true),hex(v.getUint32(8,true)).padStart(flags&1?8:3,'0'),flags,dlc,data];
}
function render(){
 const filter=$('idFilter').value.toUpperCase().replace(/^0X/,'');
 const body=$('rows');body.replaceChildren();
 for(const [seq,id,flags,dlc,data] of recent){
  if(!id.includes(filter))continue;
  const tr=body.insertRow();
  for(const s of [id,dlc,flags&2?'RTR':data.replace(/(..)/g,'$1 '),seq])tr.insertCell().textContent=s;
  if(body.rows.length===40)break;
 }
}
function choice(){return sessions.get(+$('sessions').value)}
function controls(){
 const s=choice();
 $('start').disabled=!connected||!!active||busy;
 $('rate').disabled=!!active||busy;
 $('profile').disabled=!!active||busy;
 $('stop').disabled=(!active&&!live&&!driverError)||busy;
 $('mark').disabled=!connected||!active||!sessions.get(live)?.saved||busy||!!pendingMark;
 $('clear').disabled=!s||exporting||busy||(s.id===live&&(active||!connected||!drained));
 $('save').disabled=!s||!s.saved||exporting;
 if(!s){$('part').replaceChildren();$('info').textContent='Записів немає';return}
 $('info').textContent=s.saved+' кадрів · '+s.lost+' пропущено · '+s.marks.length+' міток · RX '+s.miss+'/'+s.over+' · CAN '+s.bus;
 const n=Math.ceil(s.saved/PAGE);
 if($('part').options.length!==n){
  const old=$('part').selectedIndex;
  $('part').replaceChildren();
  for(let i=0;i<n;i++)$('part').add(new Option('Частина '+(i+1),i));
  $('part').selectedIndex=Math.max(0,old);
 }
}
function list(id){
 $('sessions').replaceChildren();
 for(const s of [...sessions.values()].sort((a,b)=>b.date-a.date))
  $('sessions').add(new Option(new Date(s.date).toLocaleString('uk-UA')+' · '+s.rate+' кбіт/с',s.id));
 if(sessions.has(id))$('sessions').value=id;
 controls();
}
async function storeBatch(p,buf){
 const old=sessions.get(p.id);
 const s=old?{...old}:{id:p.id,rate:p.rate,date:Date.now(),saved:0,next:0,lost:0,marks:[]};
 if(p.first<s.next)return;
 if(old&&!p.count&&s.miss===p.miss&&s.over===p.over&&s.bus===p.bus)return;
 const t=db.transaction(['runs','blocks'],'readwrite');
 if(p.count)t.objectStore('blocks').add(buf,[p.id,s.saved]);
 s.lost+=p.first-s.next;s.next=p.first+p.count;s.saved+=p.count;
 Object.assign(s,{miss:p.miss,over:p.over,bus:p.bus});
 t.objectStore('runs').put(s);
 await done(t);
 sessions.set(p.id,s);
 if(!old)list(p.id);
 for(let i=Math.max(0,p.count-150);i<p.count;i++){
  const [,id,flags,dlc,data]=frame(buf,i);
  recent.unshift([p.first+i+1,id,flags,dlc,data]);
 }
 recent.length=Math.min(150,recent.length);
}
async function request(url,method='GET'){
 const ctrl=new AbortController(),timer=setTimeout(()=>ctrl.abort(),3500);
 try{
  const r=await fetch(url,{method,signal:ctrl.signal,cache:'no-store'});
  if(!r.ok)throw Error('HTTP '+r.status);
  return await r.arrayBuffer();
 }finally{clearTimeout(timer)}
}
let deleting=false,pendingMark='',driverError=0,drained=false;
async function poll(){
 let delay=100;
 if(deleting){setTimeout(poll,200);return}
 try{
  const buf=await request('/api/frames?run='+live+'&from='+(sessions.get(live)?.next||0));
  const p=parse(buf), now=Date.now();
  if(live!==p.id){recent=[];previous=0;lastTime=now;live=p.id;$('fps').textContent='0'}
  active=p.active;driverError=p.err;
  if(live&&localStorage.getItem('deletedRun')!==String(live))await storeBatch(p,buf);
  const s=sessions.get(live);
  if(pendingMark&&pendingMark.id!==live){pendingMark='';$('notice').textContent='Сесія змінилася, мітку скасовано'}
  if(pendingMark&&s){
   const updated={...s,marks:[...s.marks,pendingMark]};
   const t=db.transaction('runs','readwrite');t.objectStore('runs').put(updated);await done(t);
   sessions.set(live,updated);pendingMark='';$('label').value='';
  }
  connected=true;
  const lag=s?p.total-s.next:0;drained=!lag;
  delay=lag?0:active?65:450;
  if(now-lastTime>=1000){
   $('fps').textContent=Math.round((p.total-previous)*1000/(now-lastTime));
   previous=p.total;lastTime=now;
  }
  if(now-lastDraw>230||!active){
   $('state').textContent=active?'● Запис · '+active+' кбіт/с':lag?'Дозапис…':'Зупинено';
   $('saved').textContent=s?.saved||0;$('lost').textContent=s?.lost||0;
   $('errors').textContent='RX пропуски '+p.miss+' · переповнення '+p.over+' · помилки CAN '+p.bus;
   $('warning').textContent=p.err?'Помилка TWAI '+p.err+'. Натисни Стоп.':lag?'У черзі '+lag:'';
   render();lastDraw=now;
  }
 }catch(e){
  connected=false;delay=1200;
  $('state').textContent='Запис на телефон призупинено';
  $('warning').textContent=e.name==='QuotaExceededError'?'Бракує місця. Збережи CSV.':e+' · повторне підключення…';
 }finally{controls();setTimeout(poll,delay)}
}
function csvRow(buf,i,seq,s,label=''){
 const [us,id,flags,dlc,data]=frame(buf,i);
 const safe=label?'"mark: '+label.replace(/"/g,'""')+'"':'';
 return [s.id,us,seq,s.rate,id,flags&1,(flags>>1)&1,dlc,data,safe,s.miss,s.over,s.bus].join(',')+'\r\n';
}
async function download(){
 const s=choice(),page=+$('part').value,lo=page*PAGE,hi=Math.min(s.saved,lo+PAGE);
 exporting=true;controls();
 try{
  const parts=['run,device_us,seq,rate,id_hex,extended,rtr,dlc,data_hex,marker,rx_missed_at_export,rx_overrun_at_export,bus_errors_at_export\r\n'];
  const marks=new Map();
  for(const m of s.marks)marks.set(m.at,(marks.get(m.at)||[]).concat(m.label));
  const t=db.transaction('blocks'),q=t.objectStore('blocks').openCursor(IDBKeyRange.bound([s.id,Math.max(0,lo-511)],[s.id,hi-1]));
  let count=0;
  q.onsuccess=()=>{
   const c=q.result;if(!c)return;
   const start=c.key[1],buf=c.value,p=parse(buf);
   let lines='';
   for(let i=Math.max(0,lo-start);i<p.count&&i+start<hi;i++){
    lines+=csvRow(buf,i,p.first+i+1,s,marks.get(start+i+1)?.join(' | '));count++;
   }
   parts.push(lines);c.continue();
  };
  await done(t);
  if(count!==hi-lo)throw Error('Запис неповний');
  const a=document.createElement('a');
  a.href=URL.createObjectURL(new Blob(parts,{type:'text/csv;charset=utf-8'}));
  a.download='mazda-'+s.id+'-'+(page+1)+'.csv';document.body.append(a);a.click();a.remove();
  setTimeout(()=>URL.revokeObjectURL(a.href),60000);
 }catch(e){$('notice').textContent=String(e)}
 finally{exporting=false;controls()}
}
async function mode(rate){
 busy=true;controls();$('notice').textContent='';
 try{await request('/api/mode?rate='+rate+(+rate===125?'&profile='+$('profile').value:''),'POST')}
 catch(e){$('notice').textContent='Перевір стан приймача · '+e}
 finally{busy=false;controls()}
}
$('start').onclick=()=>mode($('rate').value);
$('stop').onclick=()=>mode(0);
$('mark').onclick=()=>{
 const s=sessions.get(live);
 if(!s||!s.saved)return;
 pendingMark={at:s.saved,id:live,label:$('label').value.trim()||'Подія'};
 $('mark').disabled=true;
};
$('sessions').onchange=()=>{$('part').replaceChildren();controls()};
$('idFilter').oninput=render;
$('save').onclick=download;
$('clear').onclick=async()=>{
 const s=choice();
 if(!s||$('clear').disabled||!confirm('Видалити вибраний запис з телефона?'))return;
 busy=true;deleting=true;controls();
 try{
  const t=db.transaction(['runs','blocks'],'readwrite');
  t.objectStore('blocks').delete(range(s.id));t.objectStore('runs').delete(s.id);await done(t);
  if(s.id===live){localStorage.setItem('deletedRun',String(live));recent=[]}
  sessions.delete(s.id);list(live);
 }catch(e){$('notice').textContent=String(e)}
 finally{busy=false;deleting=false;controls()}
};
async function init(){
 const open=indexedDB.open('mazda-bk',1);
 open.onupgradeneeded=()=>{
  open.result.createObjectStore('runs',{keyPath:'id'});
  open.result.createObjectStore('blocks');
 };
 db=await result(open);
 for(const s of await result(db.transaction('runs').objectStore('runs').getAll()))sessions.set(s.id,s);
 list(0);poll();
}
setInterval(async()=>{try{const d=JSON.parse(new TextDecoder().decode(await request('/api/diag')));$('diag').textContent=d.version+' · REC '+d.rec+' · TEC '+d.tec}catch(e){}},1500);
init().catch(e=>$('warning').textContent='Не вдалося відкрити IndexedDB · '+e);
</script></html>)HTML";
