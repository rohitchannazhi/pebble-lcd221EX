// The time's room on all four sides: its ink box (hours, colon, minutes and unlit segments), the gap to the
// status row above and to the bottom bar's plate or border below (>= 4; 8 and 7-8 in the segment styles),
// and its left and right margins (4 px each in the segment styles). Spec: CustomColors 1, ColHours 0x0000FF,
// ColMinutes 0xFF00FF, ColColon 0xFF0000, ColUnlit 0x55AAAA, ColRules and ColChg 0xAA00FF.
// Usage: node clock-room.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data,W=c.width,H=c.height;const col=(x,y)=>{const k=(y*W+x)*4;return [d[k],d[k+1],d[k+2]];};
const bgc=col(2,70).join();const isbg=(x,y)=>col(x,y).join()==bgc;
const CLK=new Set(['0,0,255','255,0,255','255,0,0','85,170,170']);
let L=999,R=-1,T=999,B=-1;for(let y=60;y<175;y++)for(let x=0;x<W;x++)if(CLK.has(col(x,y).join())){L=Math.min(L,x);R=Math.max(R,x);T=Math.min(T,y);B=Math.max(B,y);}
let sb=-1;for(let y=40;y<T-1;y++)for(let x=0;x<W;x++)if(!isbg(x,y)&&!CLK.has(col(x,y).join())&&y<72)sb=Math.max(sb,y);
let below=999;for(let y=B+1;y<H&&below==999;y++)for(let x=0;x<W;x++){const v=col(x,y).join();if(!isbg(x,y)&&!CLK.has(v)){const [r,gg,bb]=col(x,y);if(r+gg+bb<600||v=='170,0,255'){below=y;break;}}}
return `clock x ${L}-${R} y ${T}-${B}  left ${L} right ${W-1-R}  above ${T-sb-1}  below ${below-B-1}`;},s.url);
console.log(s.label.padEnd(22),r);}
await b.close();})();
