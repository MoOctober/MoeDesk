'use strict';
require('../web/digits.js');
const fs=require('fs'),P=require('../web/preview-core.js'),L=require('../console/lyrics.js');
const {createCanvas,GlobalFonts}=require('@napi-rs/canvas');
const font='/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc';
if(fs.existsSync(font))GlobalFonts.registerFromPath(font,'Noto Sans CJK SC');
if(fs.existsSync(font.replace('Regular','Bold')))GlobalFonts.registerFromPath(font.replace('Regular','Bold'),'Noto Sans CJK SC');
const card=createCanvas(400,224),out=createCanvas(400,300);
const ctx=out.getContext('2d'),s=P.defaultState();
s.time={year:26,mon:12,day:22,hour:20,min:18};
s.lyricsMode='playing';
s.lyricsBits=L.render(card,'Snowlight','MoeDesk · 原创演示','微风轻轻吹过窗边','雪落无声，今天也慢慢来');
for(const mode of ['playing','waiting']){
 s.lyricsMode=mode;
 const data=P.render('lyrics',s).fb,im=ctx.createImageData(400,300);
 data.forEach((ink,i)=>{im.data.fill(ink?0:255,4*i,4*i+3);im.data[4*i+3]=255});
 ctx.putImageData(im,0,0);
 fs.writeFileSync('previews/lyrics-'+mode+'.png',out.toBuffer('image/png'));
}
console.log('400x300 lyrics previews exported');
