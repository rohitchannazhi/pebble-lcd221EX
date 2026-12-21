// The steps scale's top against the status row's digits (heart rate, steps): all three tops equal.
// Usage: node scale-top.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const lcd=px(60,78);const ink=(x,y)=>{const [R,G,B]=px(x,y);return Math.abs(R-lcd[0])+Math.abs(G-lcd[1])+Math.abs(B-lcd[2])>200};
let hr=999;for(let y=44;y<75;y++)for(let x=21;x<45;x++)if(ink(x,y))hr=Math.min(hr,y);   // heart rate digits
let st=999;for(let y=44;y<75;y++)for(let x=60;x<140;x++)if(ink(x,y))st=Math.min(st,y);  // steps / rain
let bar=999;for(let y=30;y<80;y++){let n=0;for(let x=187;x<=197;x++)if(ink(x,y))n++;if(n==11){bar=y;break;}}
return `hrTop ${hr} stepsTop ${st} barTop ${bar}`;},s.url);
const k=s.label.split(' ')[0];agg[k]=agg[k]||new Set();agg[k].add(r);}
for(const k in agg)console.log(k.padEnd(12),[...agg[k]].join(' ; '));await b.close();})();
