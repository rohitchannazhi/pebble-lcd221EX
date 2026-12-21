// The P pill (integrated panel, after noon in 12-hour time): 4 px left of the %, centred on it, 4 px over the
// battery digits, at least 4 px under the time. Usage: node p-pill.js RAW.json (ColPm cyan, ColDate yellow)
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const cy=(x,y)=>{const [R,G,B]=px(x,y);return R<90&&G>200&&B>200};
const yl=(x,y)=>{const [R,G,B]=px(x,y);return R>200&&G>200&&B<100};
const clk=(x,y)=>{const [R,G,B]=px(x,y);return (B>150&&R<90&&G<90)||(R>200&&B>200&&G<90)};
let pl=999,pr=-1,pt=999,pb=-1;for(let y=150;y<228;y++)for(let x=140;x<200;x++)if(cy(x,y)){pl=Math.min(pl,x);pr=Math.max(pr,x);pt=Math.min(pt,y);pb=Math.max(pb,y);}
// battery: % = yellow rows above the first gap; digits after
let rows=[];for(let y=150;y<228;y++){let a=false;for(let x=150;x<200;x++)if(yl(x,y))a=true;rows.push(a);}
let t=rows.indexOf(true)+150;let k=t;while(rows[k-150])k++;const qb=k-1;let dt=k;while(dt<228&&!rows[dt-150])dt++;
let ql=999,qr=-1;for(let y=t;y<=qb;y++)for(let x=150;x<200;x++)if(yl(x,y)){ql=Math.min(ql,x);qr=Math.max(qr,x);}
let cb=-1;for(let y=60;y<180;y++)for(let x=0;x<186;x++)if(clk(x,y))cb=Math.max(cb,y);
let br=-1;for(let y=172;y<185;y++)for(let x=140;x<160;x++){const [R,G,B]=px(x,y);if(R<60&&G<60&&B<60)br=Math.max(br,x);} // panel outline right
const P=pr>=0;
return P?`P ${pl}-${pr} x ${pt}-${pb} | % ${ql}-${qr} x ${t}-${qb} | P->% ${ql-pr-1} centres ${(pt+pb)/2}/${(t+qb)/2} | P->digits ${dt-pb-1} clock->P ${pt-cb-1}`
        :`(no P) % ${ql}-${qr} x ${t}-${qb}  digits top ${dt}  %->digits ${dt-qb-1}`;},s.url);
console.log(s.label.padEnd(20),r);}
await b.close();})();
