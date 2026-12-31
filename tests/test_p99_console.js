/* Smoke test actual standalone scripts in a minimal DOM and compare canvas pixels. */
const fs=require('fs'),vm=require('vm'),assert=require('node:assert/strict');
const html=fs.readFileSync('P6-离线体验.html','utf8');
const elements={},groups={};
function el(id){
  return {id,value:'',className:'',style:{},dataset:{},children:[],disabled:false,
    get textContent(){return this._text||'';},set textContent(v){this._text=v;this.children=[];},classList:{toggle(){}},focus(){},setAttribute(k,v){this[k]=v;},addEventListener(k,f){this[k]=f},
    querySelectorAll(){return this.children},getAttribute(k){return this[k]},
    appendChild(x){this.children.push(x)},click(){return this.clickHandler?.()}};
}
for(const [,id] of html.matchAll(/\bid="([\w-]+)"/g))elements[id]??=el(id);
for(const group of ['tab','layout','page','go']){
  groups[group]=[...html.matchAll(new RegExp('data-'+group+'="([^"]+)"','g'))].map(([,v])=>{
    const e=el(group+v);e.dataset[group]=v;e['data-'+group]=v;return e;
  });
}
elements.tabs.children=groups.tab;
let image,download;
elements.screen.getContext=()=>({createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),putImageData:im=>{image=im.data.slice()}});
const document={getElementById:id=>elements[id],createElement:id=>el(id),querySelectorAll:sel=>sel==='.panel'?groups.tab.map(t=>elements['tab-'+t.dataset.tab]):groups[sel.slice(6,-1)]||[]};
const context={document,location:{protocol:'file:',search:''},setInterval:()=>0,clearInterval,setTimeout:()=>0,clearTimeout,console,Uint8Array,Uint8ClampedArray,TextEncoder,atob,Buffer,confirm:()=>true,Blob,URL:{createObjectURL:b=>{download=b;return 'blob:demo'},revokeObjectURL(){}}};
const wait=()=>new Promise(r=>setImmediate(r));
const e=elements;
let nativeCanvas=null;
try{
  const {createCanvas}=require('@napi-rs/canvas');
  nativeCanvas=createCanvas(740,202);
  const c=e['history-chart'];
  c.clientWidth=740;c.getContext=()=>nativeCanvas.getContext('2d');
  c.getBoundingClientRect=()=>({left:0});
  for(const k of ['width','height'])Object.defineProperty(c,k,{get:()=>nativeCanvas[k],set:v=>{nativeCanvas[k]=v;}});
}catch(ex){if(ex.code!=='MODULE_NOT_FOUND')throw ex;}
for(const [,js] of html.matchAll(/<script>([\s\S]*?)<\/script>/g)){
  const src=js.replace('  officeBind();','  officeBind(); globalThis.desk={work,officeDemo,monitorDown,monitorRender,historyRows,readHistoryCSV,makeHistoryCSV,rangeRows,trend,trendEvents,trendSample};');
  vm.runInNewContext(src,context);
}
const go=async name=>{e.tabs.click({target:{closest:()=>groups.tab.find(t=>t.dataset.tab===name)}});await wait();await wait();};
const click=async id=>{assert(!e[id].disabled,id+' disabled');await e[id].click();await wait();await wait();};
const type=(id,v)=>{e[id].value=v;e[id].input();};
(async()=>{
  const d=context.desk;
  await go('office');
  type('work-text-0','网'.repeat(25));assert(e['office-save'].disabled);
  assert.equal(e['work-size-0'].textContent,'75 / 72');
  type('work-text-0','网'.repeat(24));assert(!e['office-save'].disabled);
  type('work-text-0','版本核对');type('work-text-1','检查会议室');type('work-meeting','16:00 周会');
  e['work-done-0'].checked=true;e['work-done-0'].change();
  assert.equal(e['work-fill'].style.width,'50%');
  await click('work-down-0');assert.equal(e['work-text-0'].value,'检查会议室');assert(e['work-done-1'].checked);
  await click('work-carry');assert.equal(e['work-text-1'].value,'');
  assert.equal(e['work-meeting'].value,'16:00 周会');
  await click('work-undo');assert.equal(e['work-text-1'].value,'版本核对');
  await go('monitor');await go('office');assert.equal(e['work-text-0'].value,'检查会议室');
  context.confirm=()=>false;await click('office-reload');assert(d.work.dirty);
  d.officeDemo.meeting='另一台设备';
  await click('office-save');assert(e['office-save'].disabled);assert(d.work.remote);
  assert.match(e['work-remote'].textContent,/另一台设备/);assert.equal(e['work-meeting'].value,'16:00 周会');
  await click('work-rebase');await click('office-save');assert(!d.work.dirty);
  assert.equal(d.officeDemo.meeting,'16:00 周会');
  console.log('PASS draft survives navigation, completion, byte limit, reorder, tidy/undo, remote conflict and explicit resolution');
  await go('monitor');
  assert.equal(d.trend.rows.length,60);
  assert.match(e['trend-events'].textContent,/DNS 失败 2/);
  assert.equal(e['history-rows'].children.length,5);
  assert.match(e['m-cpu'].textContent,/23/);d.monitorDown();assert.equal(e['m-cpu'].textContent,'—');
  await click('monitor-refresh');assert.equal(e['m-cpu'].textContent,'23%');
  d.monitorRender({...d.officeDemo,age_s:44},Date.now()-1200);
  assert.equal(e['m-cpu'].textContent,'—');
  await click('trend-rtt');assert.equal(d.trend.plot,'rtt');
  await e['history-rows'].children[0].click();assert.match(e['trend-detail'].textContent,/无响应/);
  if(nativeCanvas){
    const g=nativeCanvas.getContext('2d');
    const pixels=g.getImageData(0,0,740,202).data;
    assert(pixels.filter((v,i)=>i%4===3&&v>0).length>1500);
    if(process.env.DESK_GRAPH)fs.writeFileSync(process.env.DESK_GRAPH,nativeCanvas.toBuffer('image/png'));
    e['history-chart'].pointerdown({clientX:53});assert.equal(d.trend.pos,0);
    console.log('PASS native Canvas raster, graph hit testing and timeout detail');
  }
  for(const k of ['traffic','loss','rtt','pc'])await click('trend-'+k);
  await click('history-sd');assert.equal(d.trend.rows.length,1438);
  e['trend-range'].value='15';e['trend-range'].change();assert.equal(d.trend.view.length,15);
  await click('trend-export');const txt=await download.text();assert.equal(d.readHistoryCSV(txt).length,15);
  const src=d.trend.view[0];
  const cross=d.historyRows([{...src,date:20261231,minute:1439},{...src,date:20270101,minute:0},
      {...src,date:20270101,minute:0,cpu:98},{...src,date:20260229},{...src,dns:-2},{...src,gateway_ms:1,gateway_loss:100}]);
  assert.equal(cross.rows.length,2);assert.equal(cross.duplicates,1);assert.equal(cross.bad,3);
  assert.equal(cross.rows[1].cpu,98);assert.equal(cross.rows[1].t-cross.rows[0].t,1);
  const file=e['trend-file'];
  file.files=[new Blob(['\uFEFF'+d.makeHistoryCSV(cross.rows)+'invalid,row\n'])];await file.change();
  assert.equal(d.trend.source,'local');assert.equal(d.trend.view.length,2);assert.equal(d.trend.bad,1);
  await go('office');await go('monitor');assert.equal(d.trend.source,'local');
  file.files=[new Blob(['password,other\r\n123,456'])];await file.change();
  assert.match(e['trend-msg'].textContent,/不匹配/);assert.equal(d.trend.view.length,2);
  file.files=[{size:1048577}];await file.change();assert.match(e['trend-msg'].textContent,/1 MiB/);
  e['history-enabled'].checked=true;e['history-enabled'].change();
  await click('history-save');assert.equal(d.trend.source,'local');
  await click('history-refresh');assert.equal(d.trend.source,'device');
  console.log('PASS 4 metrics, source switching, time windows, DNS, loss, gaps, missing/invalid rows, stale live state, year boundary, duplicate samples, local CSV round trip');
})().catch(err=>{console.error(err);process.exitCode=1;});
