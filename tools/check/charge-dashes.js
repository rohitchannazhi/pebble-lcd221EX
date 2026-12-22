// The charge dashes' clearance from any text (>= 4). The RAW holds each case twice, first at battery 100,
// then (in the same order) at battery 0: the dashes are what differs, the plate's label aside.
// Spec: CustomColors 1, ColRules and ColChg 0xAA00FF, text in distinct colours (ColWeekday 0x00FF00,
// ColHours 0x0000FF, ColMinutes 0xFF00FF, ColColon 0xFF0000, ColRight 0xFF8800, ColTopRight 0x00AAFF).
// Usage: node charge-dashes.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));const n=shots.length/2;
(async()=>{const b=await chromium.launch();const p=await b.newPage();
const get=async url=>p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);return [c.width,c.height,Array.from(g.getImageData(0,0,c.width,c.height).data)];},url);
for(let i=0;i<n;i++){const [W,H,F]=await get(shots[i].url);const [,,E]=await get(shots[i+n].url);
const bg=k=>[F[k],F[k+1],F[k+2]].join();
const TXT=new Set(['0,255,0','0,0,255','255,0,255','255,0,0','0,255,255','255,136,0','0,170,255']);const bgE='170,85,255';const seg=[];for(let y=140;y<H;y++)for(let x=0;x<W;x++){const k=(y*W+x)*4;if(F[k]!=E[k]||F[k+1]!=E[k+1]||F[k+2]!=E[k+2])seg.push([x,y]);}
let pr=0,pt=-1;for(let y=150;y<190&&pt<0;y++)for(let x=0;x<90;x++){const k=(y*W+x)*4;if([F[k],F[k+1],F[k+2]].join()==bgE){pt=y;break;}}for(let y=pt;y<pt+2;y++)for(let x=0;x<90;x++){const k=(y*W+x)*4;if([F[k],F[k+1],F[k+2]].join()==bgE)pr=Math.max(pr,x);}
const segX=Math.min(...seg.filter(([x])=>x>pr+1).map(([x])=>x));const seg2=seg.filter(([x])=>x>pr+1);seg.length=0;seg.push(...seg2);
// border colour = colour of seg pixels
const col=seg.length?bg((seg[0][1]*W+seg[0][0])*4):'';
// ink in E: pixels differing from lcd bg colour sampled at (W-4, 150)? use mode of row 150
const cnt={};for(let x=0;x<W;x++){const c=bg((150*W+x)*4);cnt[c]=(cnt[c]||0)+1;}const lcd=Object.entries(cnt).sort((a,b)=>b[1]-a[1])[0][0];
// connected component of border-colour pixels touching seg in F
const isB=(x,y)=>x>=0&&y>=0&&x<W&&y<H&&bg((y*W+x)*4)==col;const mark=new Set();const st=[...seg];
while(st.length){const [x,y]=st.pop();const key=y*W+x;if(mark.has(key))continue;if(!isB(x,y))continue;mark.add(key);st.push([x+1,y],[x-1,y],[x,y+1],[x,y-1]);}
let best=99,at=null;const segS=new Set(seg.map(([x,y])=>y*W+x));
for(let y=120;y<H;y++)for(let x=0;x<W;x++){const k=y*W+x;if(mark.has(k)||segS.has(k))continue;const c=bg(k*4);if(!TXT.has(c))continue;
 for(const [sx,sy] of seg){const dd=Math.max(Math.abs(sx-x),Math.abs(sy-y));if(dd<best){best=dd;at=[x,y,sx,sy,c];}}}
console.log(shots[i].label.padEnd(20),"plateR",pr,"firstSeg",segX,"plate->seg",segX-pr-1,'segpx',seg.length,'min gap to other ink',best-1,JSON.stringify(at));}
await b.close();})();
