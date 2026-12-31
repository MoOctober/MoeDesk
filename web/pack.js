function packInk(rgba,threshold){
 const bits=new Uint8Array(rgba.length/32);
 for(let i=0;i<rgba.length;i+=4){
  const gray=299*rgba[i]+587*rgba[i+1]+114*rgba[i+2];
  if(gray<threshold*1000) bits[i>>5]|=128>>((i>>2)&7);
 }
 return bits;
}
if(typeof module!=='undefined')module.exports=packInk;
