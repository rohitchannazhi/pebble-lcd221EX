// right-edge alignment (integrated): steps column (green), PM pill / BT (status row), battery digits and % ; clock-column gap; bracket vs clock rows
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;
const rgb=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const isG=(x,y)=>{const [R,G,B]=rgb(x,y);return G>200&&R<90&&B<90};
const isT=(x,y)=>{const [R,G,B]=rgb(x,y);return (B>150&&R<90&&G<90)||(R>200&&G<90)};
const isY=(x,y)=>{const [R,G,B]=rgb(x,y);return R>200&&G>200&&B<90};   // battery yellow
const isPM=(x,y)=>{const [R,G,B]=rgb(x,y);return R<90&&G>200&&B>200}; // PM cyan
let colR=-1,colL=1e9,colT=1e9,colB=-1,tR=-1,tT=1e9,tB=-1,batR=-1,pmR=-1;
for(let y=40;y<228;y++)for(let x=0;x<200;x++){
 if(isG(x,y)&&x>150&&y>80){colR=Math.max(colR,x);colL=Math.min(colL,x);colT=Math.min(colT,y);colB=Math.max(colB,y);}
 if(isT(x,y)&&y>80&&y<175){tR=Math.max(tR,x);tT=Math.min(tT,y);tB=Math.max(tB,y);}
 if(isY(x,y)&&y>150)batR=Math.max(batR,x);
 if(isPM(x,y)&&y<80)pmR=Math.max(pmR,x);}
return {colR,pmR,batR,gap:colL-tR-1,top:colT-tT,bot:colB-tB};},s.url);
const k=s.label.split(' ')[0];const a=agg[k]=agg[k]||{};for(const f in r){a[f]=a[f]||new Set();a[f].add(r[f]);}}
for(const k in agg)console.log(k.padEnd(12),Object.entries(agg[k]).map(([f,v])=>f+'='+[...v].sort((x,y)=>x-y).join('/')).join(' '));
await b.close();})();
