// Status row (integrated panel): the items left to right (ink x ranges, items closer than 5 px merged) and
// the gaps between them (8 px expected between heart rate, rain, steps, Bluetooth / PM).
// Usage: node status-row.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const lcd=[d[0],d[1],d[2]];
const ink=(x,y)=>{const i=(y*W+x)*4;return Math.abs(d[i]-lcd[0])+Math.abs(d[i+1]-lcd[1])+Math.abs(d[i+2]-lcd[2])>200};
// status row band y 52..72: ink column runs
const cols=[];for(let x=0;x<200;x++){let a=false;for(let y=52;y<74;y++)if(ink(x,y))a=true;cols.push(a);}
const runs=[];let st=-1;for(let x=0;x<=200;x++){if(x<200&&cols[x]){if(st<0)st=x;}else if(st>=0){runs.push([st,x-1]);st=-1;}}
// merge runs with gaps <5 into items
const items=[];for(const r of runs){if(items.length&&r[0]-items[items.length-1][1]-1<5)items[items.length-1][1]=r[1];else items.push(r.slice());}
return items.map(i=>i.join('-')).join(' | ')+'  gaps '+items.slice(1).map((it,k)=>it[0]-items[k][1]-1).join(',');},s.url);
console.log(s.label.padEnd(38),r);}
await b.close();})();
