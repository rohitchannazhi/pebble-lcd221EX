// Steps count and scale (integrated panel): count top vs temperature top, count right edge, gap count-temperature,
// gap above the scale, scale bottom vs clock bottom, temperature right vs PM right, scale-to-% gap.
// Usage: node steps-count.js RAW.json   (labels must start with the style name; specs use the README colours)
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const P=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const green=(x,y)=>{const [R,G,B]=P(x,y);return G>200&&R<90&&B<90};
const rowAny=[];for(let y=0;y<228;y++){let a=false;for(let x=180;x<=199;x++)if(green(x,y))a=true;rowAny.push(a);}
let brB=-1;for(let y=227;y>=0;y--)if(rowAny[y]){brB=y;break;}
let brT=-1;const full=y=>{for(let x=187;x<=197;x++)if(!green(x,y))return false;return true;};
const leg=y=>green(187,y)&&green(188,y)&&green(196,y)&&green(197,y)&&[189,190,191,192,193,194,195].every(x=>!green(x,y));
for(let y=1;y<=brB-4;y++)if(full(y)&&full(y+1)&&leg(y+2)&&leg(y+3)&&leg(y+4)){brT=y;break;}
let cntT=1e9,cntB=-1,cntR=-1,cntL=1e9;for(let y=0;y<brT;y++)for(let x=150;x<200;x++)if(green(x,y)){cntT=Math.min(cntT,y);cntB=Math.max(cntB,y);cntR=Math.max(cntR,x);cntL=Math.min(cntL,x);}
let tT=1e9,tB=-1,tR=-1,pmR=-1,clkT=1e9,clkB=-1,pct=1e9;
for(let y=0;y<228;y++)for(let x=100;x<200;x++){const [R,G,B]=P(x,y);
 if(R>200&&G>120&&G<200&&B<60&&y<70&&x>=140){tT=Math.min(tT,y);tB=Math.max(tB,y);tR=Math.max(tR,x);}
 if(R<90&&G>200&&B>200&&y<80&&y>45)pmR=Math.max(pmR,x);
 if(((B>150&&R<90&&G<90)||(R>200&&B>200&&G<90))&&y>80&&y<175){clkT=Math.min(clkT,y);clkB=Math.max(clkB,y);}
 if(R>200&&G>200&&B<90&&y>150)pct=Math.min(pct,y);}
return {cntL_tempR:cntL-tR-1,cntTop_tempTop:cntT-tT,cntRight:cntR,barTopGap:brT-Math.max(tB,cntB)-1,barBot_clockBot:brB-clkB,tempR_pmR:tR-pmR,pctGap:pct-brB-1};},s.url);
const k=s.label.split(' ')[0];const a=agg[k]=agg[k]||{};for(const f in r){a[f]=a[f]||new Set();a[f].add(r[f]);}}
for(const k in agg)console.log(k.padEnd(12),Object.entries(agg[k]).map(([f,v])=>f+'='+[...v].sort((x,y)=>x-y).join('/')).join(' '));
await b.close();})();
