/* Run the six actual embedded scripts without a network or a board. */
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const {createCanvas}=require('@napi-rs/canvas');
const html=fs.readFileSync(process.argv[2]||'MoeDesk-P10.1-Simulator.html','utf8');
const e={},canvas=createCanvas(400,300);
let downloads=[];
for(const m of html.matchAll(/<(\w+)[^>]*?\bid="([^"]+)"([^>]*)>([^<]*)/g)){
 const [,tag,id,attrs,text]=m;
 e[id]={value:attrs.match(/value="([^"]*)"/)?.[1]||'',textContent:text,checked:attrs.includes('checked'),
        tagName:tag.toUpperCase(),disabled:attrs.includes('disabled'),setAttribute(k,v){this[k]=v;}};
}
e.layout.value='6';e.layout.selectedOptions=[{textContent:'G · 星光时钟'}];e.scenario.value='normal';
const doc={getElementById:id=>e[id],querySelector:()=>canvas,
 createElement:tag=>tag==='canvas'?createCanvas(400,224):{click(){downloads.push([this.download,this.href]);}}};
const ctx=vm.createContext({document:doc,console,atob,Uint8ClampedArray,Uint8Array,setInterval:()=>0,performance,Blob,URL,setTimeout});
const scripts=Array.from(html.matchAll(/<script>([\s\S]*?)<\/script>/g),m=>m[1]);
assert.equal(scripts.length,6);assert(!/<script src=|<link |<a href=/.test(html));
for(const body of scripts)vm.runInContext(body,ctx);
const frame=()=>canvas.toBuffer('image/png').toString('base64');
const home=frame(),modes=new Set();
for(let i=0;i<8;i++){
 for(let j=0;j<3;j++)e['clock-'+j].checked=!(i&(1<<j));
 doc.oninput();modes.add(frame());
}
assert.equal(modes.size,8);
for(let j=0;j<3;j++)e['clock-'+j].checked=true;
doc.oninput();assert.equal(frame(),home);
const overlays=new Set();
for(let i=1;i<=8;i++){
 e.overlay.value=String(i);e.overlay.onchange();assert(!e.file.disabled);overlays.add(frame());
}
assert.equal(overlays.size,8);
e.overlay.value='0';e.overlay.onchange();
const screens=new Set();
assert(e.file.disabled);
for(let i=0;i<7;i++){
 e.layout.value=String(i);e.layout.onchange();screens.add(frame());
 assert.equal(e.file.disabled,i===6);
}
assert.equal(screens.size,7);assert.equal(frame(),home);
for(const mode of ['normal','edge','offline']){
 e.scenario.value=mode;doc.oninput();
 const shown=new Set();
 for(const page of ['home','clock','lyrics','daily','wallpaper','work','network','pc']){
    e[page].onclick();shown.add(frame());
    const data=canvas.getContext('2d').getImageData(0,0,400,300).data;
    for(let i=0;i<data.length;i+=4)assert((data[i]===0||data[i]===255)&&data[i]===data[i+1]&&data[i]===data[i+2]&&data[i+3]===255);
    assert.equal(e[page]['aria-pressed'],'true');
 }
 assert.equal(shown.size,8);
}
e.scenario.value='normal';e.home.onclick();e.weather.checked=false;doc.oninput();assert.notEqual(frame(),home);
e.weather.checked=true;e.wifi.checked=false;doc.oninput();assert.notEqual(frame(),home);
e.wifi.checked=true;e.battery.value='0';doc.oninput();assert.notEqual(frame(),home);
e.save.onclick();assert.equal(downloads[0][0],'home.png');assert(downloads[0][1].startsWith('data:image/png;base64,'));
console.log('PASS single-file offline simulator: seven themes, eight pages × three states, real Canvas black/white pixels, weather, battery, Wi-Fi and PNG export');
