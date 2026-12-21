// Top row: the weekday/day ink top (ColWeekday), the temperature's digits and degree mark tops (ColRight), and
// the temperature's right edge. All three tops must be equal. Usage: node top-row.js RAW.json (labels start with the style)
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
let wt=999,tt=999,dt=999,tr=-1;
const og=(x,y)=>{const [R,G,B]=px(x,y);return R>200&&G>100&&G<200&&B<100};
for(let y=0;y<46;y++)for(let x=0;x<200;x++)if(og(x,y)&&x>=150)tr=Math.max(tr,x);
for(let y=0;y<46;y++)for(let x=0;x<200;x++){const [R,G,B]=px(x,y);
 if(G>200&&R<120&&B<120&&x>=20&&x<110)wt=Math.min(wt,y);  // (x >= 20: not the steps count of the bottom-bar layout)
 if(og(x,y)){ if(x>tr-7){dt=Math.min(dt,y);} else if(x>=150) tt=Math.min(tt,y);}}
return `dayTop ${wt} tempTop ${tt} degTop ${dt} right ${tr}`;},s.url);
const k=s.label.split(' ')[0];agg[k]=agg[k]||new Set();agg[k].add(r);}
for(const k in agg)console.log(k.padEnd(12),[...agg[k]].join(' ; '));await b.close();})();
