#pragma once

// Shared with tools/build_maps.mjs. Decode geometry, not labels or POIs.
// Rasterization runs off the ESP32: in the browser or at atlas generation time.
static const char MAP_SCRIPT[] PROGMEM = R"MAP(
async function radarMap(canvas,lat,lon,nm,load=fetch){
 const rad=Math.PI/180, origin=lat*rad, span=nm/3440.065;
 const sin=Math.sin(origin),cos=Math.cos(origin);
 if(Math.abs(origin)+span>85*rad)throw Error('Outside map coverage');
 const z=Math.max(0,Math.min(14,Math.round(Math.log2(Math.PI*cos/span))));
 const n=2**z, mid=n*(lon+180)/360;
 const dx=n*Math.asin(Math.sin(span)/cos)/(2*Math.PI);
 const tileY=a=>n*(1-Math.asinh(Math.tan(a))/Math.PI)/2;
 const meta=await load('https://tiles.openfreemap.org/planet');
 if(!meta.ok)throw Error('Map metadata unavailable');
 const url=(await meta.json()).tiles[0];
 if(!url.startsWith('https://tiles.openfreemap.org/'))throw Error('Unexpected map host');
 canvas.width=canvas.height=200;
 const ctx=canvas.getContext('2d',{willReadFrequently:true});
 ctx.fillStyle='#555';ctx.fillRect(0,0,200,200);
 const decoder=new TextDecoder();
 // Mapbox Vector Tile: protobuf varints, length-delimited fields and fixed numbers.
 function reader(buf){
  let pos=0;
  function read(){
   let v=0;
   for(let scale=1;scale<2**64;scale*=128){
    if(pos>=buf.length)break;
    const b=buf[pos++];v+=(b&127)*scale;
    if(b<128)return v;
   }
   throw Error('Bad vector tile');
  }
  function each(fn){
   while(pos<buf.length){
    const key=read(),wire=key&7,id=key>>3;
    if(wire===0)fn(id,read());
    else if(wire===2){
     const len=read();
     if(pos+len>buf.length)throw Error('Short vector tile');
     fn(id,buf.subarray(pos,pos+len));pos+=len;
    }else if(wire===1||wire===5)pos+=wire===1?8:4;
    else throw Error('Unknown vector tile encoding');
   }
  }
  return {read,each,more:()=>pos<buf.length};
 }
 function draw(buf,x,y){
  reader(buf).each((field,layer)=>{
   if(field!==3)return;
   let name,extent=4096;
   const features=[];
   reader(layer).each((k,v)=>{
    if(k===1)name=decoder.decode(v);
    if(k===2)features.push(v);
    if(k===5)extent=v;
   });
   if(!['water','waterway','transportation','aeroway','landuse','boundary'].includes(name))return;
   function project(i,j){
    const a=Math.atan(Math.sinh(Math.PI*(1-2*(y+j/extent)/n)));
    const b=(x+i/extent-mid)*2*Math.PI/n;
    const e=Math.sin(b)*Math.cos(a),u=cos*Math.sin(a)-sin*Math.cos(a)*Math.cos(b);
    const len=Math.hypot(e,u),dot=sin*Math.sin(a)+cos*Math.cos(a)*Math.cos(b);
    const scale=len?100*Math.atan2(len,dot)/(span*len):0;
    return [100+scale*e,100-scale*u];
   }
   ctx.save();ctx.beginPath();
   for(const [i,j] of [[0,0],[extent,0],[extent,extent],[0,extent]])ctx.lineTo(...project(i,j));
   ctx.closePath();ctx.clip();
   for(const f of features){
    let type,geometry;
    reader(f).each((k,v)=>{if(k===3)type=v;if(k===4)geometry=v});
    if(!geometry||!(type===2||type===3))continue;
    const g=reader(geometry),delta=()=>{const v=g.read();return (v>>>1)^-(v&1)};
    ctx.beginPath();let i=0,j=0;
    while(g.more()){
     const cmd=g.read(),id=cmd&7,count=cmd>>>3;
     if(id===7){ctx.closePath();continue}
     if((id!==1&&id!==2)||count>geometry.length)throw Error('Bad geometry');
     for(let k=0;k<count;k++){
      i+=delta();j+=delta();
      const point=project(i,j);
      if(id===1)ctx.moveTo(...point);else ctx.lineTo(...point);
     }
    }
    if(type===3){
     ctx.fillStyle=name==='water'?'#000':name==='aeroway'?'#fff':'#999';
     ctx.fill('evenodd');
    }else{
     ctx.lineWidth=name==='aeroway'?2:name==='boundary'?0.55:1.05;
     ctx.strokeStyle=name==='waterway'?'#000':'#fff';ctx.stroke();
    }
   }
   ctx.restore();
  });
 }
 for(let y=Math.floor(tileY(origin+span));y<=Math.floor(tileY(origin-span));y++){
  for(let x=Math.floor(mid-dx);x<=Math.floor(mid+dx);x++){
   const res=await load(url.replace('{z}',z).replace('{x}',(x+n)%n).replace('{y}',y));
   if(!res.ok)throw Error('Map tile unavailable');
   draw(new Uint8Array(await res.arrayBuffer()),x,y);
  }
 }
 const rgba=ctx.getImageData(0,0,200,200).data,packed=new Uint8Array(10000);
 for(let i=0;i<40000;i++)packed[i>>2]|=Math.round(rgba[4*i]/85)<<((i&3)*2);
 return packed;
}
)MAP";
