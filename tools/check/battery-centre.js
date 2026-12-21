// Battery centring (integrated panel): the digits' solid ink room left (from x 163) and right (to x 197),
// within 1 px when not 100; and the %'s right edge on the digits'. Usage: node battery-centre.js RAW.json
// (use battery 100, 80, 10 and 5 in every style)
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const yl=(x,y)=>{const [R,G,B]=px(x,y);return R>200&&G>200&&B<100};
let l=999,r=-1,pl=999,pr=-1,top=999,bot=-1;for(let y=172;y<228;y++)for(let x=150;x<200;x++)if(yl(x,y)){l=Math.min(l,x);r=Math.max(r,x);top=Math.min(top,y);bot=Math.max(bot,y);}
// digits: rows below the % ; find % rows = topmost run
const rows=[];for(let y=top;y<=bot;y++){let a=false;for(let x=150;x<200;x++)if(yl(x,y))a=true;rows.push(a);}
let k=0;while(k<rows.length&&rows[k])k++;const pctB=top+k-1;let dt=top+k;while(dt<=bot&&!rows[dt-top])dt++;
let dl=999,dr=-1;for(let y=dt;y<=bot;y++)for(let x=150;x<200;x++)if(yl(x,y)){dl=Math.min(dl,x);dr=Math.max(dr,x);}
let ql=999,qr=-1;for(let y=top;y<=pctB;y++)for(let x=150;x<200;x++)if(yl(x,y)){ql=Math.min(ql,x);qr=Math.max(qr,x);}
return `digits ${dl}-${dr} (left room ${dl-163}, right room ${197-dr}) pctR-digR ${qr-dr} pctGap ${dt-pctB-1}`;},s.url);
console.log(s.label.padEnd(18),r);}
await b.close();})();
