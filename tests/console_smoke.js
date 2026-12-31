const fs=require('fs'),assert=require('node:assert/strict'),vm=require('vm');
const html=fs.readFileSync('console/index.html','utf8');
const elements={};
function element(id){
 const fields={};
 return {id,value:'',className:'',children:[],style:{},dataset:{},classList:{toggle(){}},setAttribute(){},focus(){},getAttribute(k){return this[k]},addEventListener(k,f){this[k]=f},
 append(...x){this.children.push(...x)},appendChild(x){this.children.push(x)},querySelector(k){return fields[k]??=element(k)},querySelectorAll(){return this.children}};
}
for(const [,id] of html.matchAll(/id="([^"]+)"/g))elements[id]=element(id);
const tabs=Array.from(html.matchAll(/data-tab="([^"]+)"/g),([,name])=>({getAttribute:()=>name}));
elements.tabs.children=tabs;
const document={getElementById:id=>elements[id],createElement:element,querySelectorAll:sel=>sel==='.panel'?tabs.map(t=>elements['tab-'+t.getAttribute()]):[]};
const ctx={document,location:{search:'?mock=1'},setInterval:()=>0,clearInterval,setTimeout,clearTimeout,console,Blob,TextEncoder};
vm.runInNewContext(fs.readFileSync('console/app.js','utf8'),ctx);
elements['gate-password'].value=elements['gate-confirm'].value='demo-pass';
elements['gate-form'].submit({preventDefault(){}});
setTimeout(()=>{
 assert.equal(elements.workspace.className,'');
 assert.equal(elements['d-page'].textContent,'首页 · A');
 assert.equal(elements['c-quotes'],undefined);
 assert.equal(tabs.length,12);
 for(const tab of tabs){
  elements.tabs.click({target:{closest:()=>tab}});
  assert.equal(elements['tab-'+tab.getAttribute()].className,'panel');
 }
 console.log('console mock setup, dashboard, no quotes and 12 tabs OK');
},300);
setTimeout(async()=>{
 const q=elements;
 q.question.value='测试';
 await q.ask.click();
 assert.match(q.answer.textContent,/模拟数据/);
 assert.match(q.usage.textContent,/24 Token/);
 await q.balance.click();
 assert.match(q.funds.textContent,/8.80 CNY/);
 ctx.confirm=()=>true;
 ctx.Uint8Array=Uint8Array;
 let frame;
 q['art-preview'].getContext=()=>({getImageData:(x,y,w,h)=>({data:new Uint8Array(w*h*4)}),putImageData:x=>frame=x.data});
 for(let i=0;i<3;i++){
  q['art-slot'].value=String(i);
  const buf=fs.readFileSync('assets/yoshino/ART'+i+'.BIN');
  q['art-source'].files=[{name:'test.bin',arrayBuffer:async()=>buf}];
  await q['art-source'].change();
  assert.equal(frame.length,buf.length*32);
  for(let k=0;k<buf.length*8;k++)assert.equal(frame[k*4],buf[k>>3]&(128>>(k%8))?0:255);
  await q['art-send'].click();
  assert.match(q['art-msg'].textContent,/已保存/);
 }
 q['art-slot'].value='0';q['art-slot'].input();
 assert.equal(q['art-send'].disabled,true);
 console.log('AI mock, three BIN previews and mismatch rejection OK');
},450);
setTimeout(async()=>{
 const q=elements;
 ctx.performance={now:()=>10000};
 ctx.MoeLyrics=Object.assign({},require('../console/lyrics.js'),{render:()=>new Uint8Array(11200)});
 q['music-demo-download'].href=html.match(/id="music-demo-download"[^>]*href="([^"]+)"/)[1];
 await q['music-demo-load'].click();
 assert.match(q['music-message'].textContent,/已导入 8 行/);
 assert.equal(q['music-title'].value,'雪落在窗前');
 assert.equal(q['music-seek'].value,0);
 q['music-start'].click();
 await new Promise(r=>setTimeout(r,20));
 assert.match(q['music-message'].textContent,/同步中/);
 await q['music-stop'].click();
 console.log('P6.1 sample one-click load/start/stop OK');
 q['music-file'].files=[{name:'test.lrc',size:64,text:async()=>fs.readFileSync('tests/lrc.fixture','utf8')}];
 await q['music-file'].change();
 assert.match(q['music-message'].textContent,/已导入 4 行/);
 q['music-start'].click();
 await new Promise(r=>setTimeout(r,20));
 assert.match(q['music-message'].textContent,/同步中/);
 q['music-pause'].click();
 await new Promise(r=>setTimeout(r,20));
 assert.match(q['music-message'].textContent,/已暂停/);
 q['music-seek'].value='5.5';q['music-jump'].click();
 await new Promise(r=>setTimeout(r,20));
 assert.match(q['music-message'].textContent,/3 \/ 4/);
 await q['music-page'].click();
 assert.equal(q['d-page'].textContent,'歌词');
 await q['music-stop'].click();
 assert.match(q['music-message'].textContent,/同步停止/);
 console.log('LRC console controls, page switch, and P6 mock OK');
},700);
setTimeout(async()=>{
 const q=elements;
 ctx.confirm=()=>true;
 q['music-policy'].value='windows';
 await q['music-policy-save'].click();
 assert.match(q['music-policy-status'].textContent,/已应用/);
 assert.match(q['music-active'].textContent,/Windows/);
 q['music-start'].click(); await new Promise(r=>setTimeout(r,10));
 assert.match(q['music-message'].textContent,/锁定/);
 q['music-policy'].value='web';await q['music-policy-save'].click();
 q['music-start'].click();await new Promise(r=>setTimeout(r,10));
 assert.match(q['music-message'].textContent,/同步中/);
 await q['music-stop'].click();
 console.log('Console source policy lock / release OK');
},1200);
