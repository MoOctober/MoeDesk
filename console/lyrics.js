/* LRC parser and monochrome composition. No remote lookup or music playback. */
(function(root){
 function parse(text){
  if(typeof text!=='string'||text.length>262144)throw Error('LRC 文件太大');
  const rows=[],offset=Math.max(-60000000,Math.min(60000000,Number((text.match(/\[offset:([+-]?\d+)\]/i)||[])[1]||0)));
  const tag=k=>(text.match(new RegExp('\\['+k+':([^\\]\\r\\n]*)\\]','i'))||[])[1]||'';
  for(const line of text.split(/\r?\n/)){
    const stamps=Array.from(line.matchAll(/\[(\d{1,3}):([0-5]\d)(?:[.:](\d{1,3}))?\]/g));
    if(!stamps.length)continue;
    const value=line.slice(stamps[stamps.length-1].index+stamps[stamps.length-1][0].length).trim();
    for(const m of stamps){
      rows.push({ms:Math.max(0,Number(m[1])*60000+Number(m[2])*1000+Number((m[3]||'').padEnd(3,'0'))+offset),text:Array.from(value).slice(0,240).join('')});
      if(rows.length>10000)throw Error('LRC 行数过多');
    }
  }
  if(!rows.length)throw Error('找不到有效时间戳');
  rows.sort((a,b)=>a.ms-b.ms);
  // The first nonempty line owns the timestamp. Preserve a distinct
  // second line for translation without advancing the playback index.
  const grouped=[];
  for(const row of rows){
    const last=grouped[grouped.length-1];
    if(!last||last.ms!==row.ms)grouped.push(row);
    else if(!last.text)last.text=row.text;
    else if(row.text&&row.text!==last.text&&!last.secondary)last.secondary=row.text;
  }
  return {title:tag('ti'),artist:tag('ar'),rows:grouped};
 }
 function at(rows,ms){
  let lo=0,hi=rows.length;
  while(lo<hi){let m=(lo+hi)>>>1;if(rows[m].ms<=ms)lo=m+1;else hi=m}
  return lo-1;
 }
 function render(canvas,title,artist,line,next){
  canvas.width=400;canvas.height=224;
  const g=canvas.getContext('2d');
  g.fillStyle='#fff';g.fillRect(0,0,400,224);
  g.fillStyle='#000';g.textAlign='left';g.textBaseline='alphabetic';
  const font=(px,bold=false)=>g.font=(bold?'600 ':'')+px+'px "Noto Sans CJK SC", "Microsoft YaHei", sans-serif';
  function wrap(value,width,max){
    const result=[];let row='';
    for(const ch of String(value||'')){
      if(ch==='\n'||g.measureText(row+ch).width>width){
        result.push(row);row=ch==='\n'?'':ch;
        if(result.length===max){let r=result[max-1];while(r&&g.measureText(r+'…').width>width)r=Array.from(r).slice(0,-1).join('');result[max-1]=r+'…';return result}
      }else row+=ch;
    }
    if(row||!result.length)result.push(row);
    return result;
  }
  for(const [radius,ink] of [[17,'#000'],[12,'#fff'],[10,'#000'],[6,'#fff'],[2,'#000']]){
    g.fillStyle=ink;g.beginPath();g.arc(34,28,radius,0,2*Math.PI);g.fill();
  }
  font(19,true);g.fillText(wrap(title||'MoeDesk Music',318,1)[0],64,artist?24:35);
  if(artist){font(14);g.fillText(wrap(artist,318,1)[0],64,45);}
  g.fillRect(16,56,368,1);g.textAlign='center';
  function block(value,sizes,bold,single,double,step){
    let rows;
    for(const size of sizes){
      font(size,bold);rows=wrap(value,364,2);
      if(!rows[rows.length-1].endsWith('…'))break;
    }
    rows.forEach((row,i)=>g.fillText(row,200,rows.length===1?single:double+i*step));
  }
  const secondary=String(next||'').trim(),shift=secondary?0:36;
  block(String(line||'').trim()||'♪',[27,23,20],true,113+shift,96+shift,34);
  if(secondary){
    g.fillRect(176,148,19,1);g.fillRect(205,148,19,1);g.fillRect(198,147,4,4);
    block(secondary,[18,16,14],false,191,178,25);
  }
  const im=g.getImageData(0,0,400,224),p=im.data,bits=new Uint8Array(11200);
  for(let j=0;j<89600;j++){
    const i=j*4,b=299*p[i]+587*p[i+1]+114*p[i+2]<170000;
    if(b)bits[j>>3]|=128>>(j%8);
    p[i]=p[i+1]=p[i+2]=b?0:255;p[i+3]=255;
  }
  g.putImageData(im,0,0);
  return bits;
 }
 const api={parse,at,render};
 if(typeof module==='object'&&module.exports)module.exports=api;else root.MoeLyrics=api;
})(typeof globalThis!=='undefined'?globalThis:this);
