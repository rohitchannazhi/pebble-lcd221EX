// gaps (per row, horizontal) between hours (blue), colon (red) and minutes (magenta) ink; and steps (green) to time
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const res={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;
const cls=(x,y)=>{const i=(y*W+x)*4,R=d[i],G=d[i+1],B=d[i+2];if(G>200&&R<90&&B<90)return 's';if(B>200&&R<90&&G<90)return 'h';if(R>200&&G<90&&B<90)return 'c';if(R>200&&B>200&&G<90)return 'm';return null;};
let hc=1e9,cm=1e9,st=1e9;
for(let y=66;y<180;y++){let sr=-1,hr=-1,cl=1e9,cr=-1,ml=1e9,tl=1e9;
 for(let x=0;x<200;x++){const k=cls(x,y);if(k==='s'&&x>6)sr=x;if(k==='h'){hr=x;tl=Math.min(tl,x);}if(k==='c'){cl=Math.min(cl,x);cr=x;}if(k==='m'){ml=Math.min(ml,x);tl=Math.min(tl,x);}}
 if(hr>=0&&cl<1e9)hc=Math.min(hc,cl-hr-1); if(cr>=0&&ml<1e9)cm=Math.min(cm,ml-cr-1); if(sr>=0&&tl<1e9)st=Math.min(st,tl-sr-1);}
return {hc,cm,st};},s.url);
const k=s.label.split(' ')[0]+' '+s.label.split(' ')[1];res[k]=res[k]||{hc:1e9,cm:1e9,st:1e9};for(const f of ['hc','cm','st'])res[k][f]=Math.min(res[k][f],r[f]);}
for(const k in res)console.log(k.padEnd(22),'hours-colon',res[k].hc,'colon-min',res[k].cm,'steps-time',res[k].st>1e8?'-':res[k].st);
await b.close();})();
