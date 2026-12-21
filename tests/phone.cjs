// Exercise the actual embedded script in a browser with real IndexedDB.
const fs=require('node:fs');
const {execFileSync}=require('node:child_process');
const html=fs.readFileSync('src/phone.h','utf8').split('R"HTML(')[1].split(')HTML"')[0];
const test=`
async function check(){
 let calls=0;
 window.fetch=async url=>{
  ++calls;
  const start=calls===1?0:9;
  const b=new ArrayBuffer(44+22*2),v=new DataView(b);
  for(const [off,n] of [[0,111],[4,125],[8,125],[28,start],[36,start+2],[44,123],[52,513],[66,456],[74,514]])v.setUint32(off,n,true);
  v.setUint8(57,1);v.setUint8(58,255);v.setUint8(78,3);
  return new Response(b);
 };
 const schedule=window.setTimeout;
 window.setTimeout=(fn,ms)=>fn===poll?0:schedule(fn,ms);
 await init();
 for(let i=0;i<100&&!connected;i++)await new Promise(r=>schedule(r,25));
 if(choice()?.saved!==2)throw Error('initial '+$('warning').textContent);
 $('label').value='door';$('mark').click();
 await poll();
 if(choice().lost!==7||choice().saved!==4||choice().marks[0].at!==2)throw Error('resume');
 const t=db.transaction('blocks');
 const blocks=await result(t.objectStore('blocks').getAll());
 if(blocks.length!==2||frame(blocks[0],0)[4]!=='FF'||frame(blocks[0],1)[2]!==3)throw Error('binary');
 let blob;
 URL.createObjectURL=b=>{blob=b;return 'blob:test'};
 HTMLAnchorElement.prototype.click=()=>{};
 await download();
 const csv=await blob.text();
 if(!csv.includes('mark: door')||!csv.includes('111,123,10,125,201,0,0,1,FF')||csv.trim().split('\\n').length!==5)throw Error(csv);
 document.body.textContent='PASS';
}
check().catch(e=>document.body.textContent='FAIL '+e);
`;
const file='/tmp/mazda-test.html';
fs.writeFileSync(file,html.split('init().catch(')[0]+test+'</script></html>');
(async()=>{
 const browser=await require('puppeteer-core').launch({executablePath:'/usr/bin/google-chrome',args:['--no-sandbox']});
 try{
  const page=await browser.newPage();
  page.on('pageerror',e=>console.error(e));
  await page.goto('file://'+file);
  await page.waitForFunction(()=>/^(PASS|FAIL)/.test(document.body.textContent));
  const state=await page.evaluate(()=>document.body.textContent);
  if(state!=='PASS')throw Error(state);
 }finally{await browser.close()}
})().catch(e=>{console.error(e);process.exitCode=1});
