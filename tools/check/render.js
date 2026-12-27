// Renders the face (src/pkjs/preview-data.js) for each entry of a JSON spec, then a labelled montage.
const { chromium } = require('playwright');
const fs = require('fs');
const R = require('path').join(__dirname, '../../src/pkjs/');
const config = require(R + 'config');
const data = require(R + 'preview-data');
const migrate = require(R + 'migrate');  // (specs may use the older settings' names)
function defaults() {
  const out = {};
  (function walk(items) {
    items.forEach((it) => {
      if (it.items) return walk(it.items);
      if (!it.messageKey || it.defaultValue === undefined) return;
      let v = it.defaultValue;
      if (it.type === 'color') v = parseInt(v, 16);
      else if (typeof v === 'boolean') v = v ? 1 : 0;
      out[it.messageKey] = v;
    });
  })(config);
  return out;
}
const specs = JSON.parse(fs.readFileSync(process.argv[2]));
const outPng = process.argv[3];
const page = `<!doctype html><body style="margin:0"><script>
var D = ${JSON.stringify({ wasm: data.wasm, fonts: data.fonts })};
function bytes(b){var s=atob(b),o=new Uint8Array(s.length);for(var i=0;i<s.length;i++)o[i]=s.charCodeAt(i);return o;}
var fonts=D.fonts.map(bytes), api, W=200, H=228;
function heap(){return new Uint8Array(api.memory.buffer);}
function cstr(p){var u=heap(),s='';while(u[p])s+=String.fromCharCode(u[p++]);try{return decodeURIComponent(escape(s));}catch(e){return s;}}
var sc=document.createElement('canvas');sc.width=W;sc.height=40;var pen=sc.getContext('2d',{willReadFrequently:true});
var FAMILY='bold %spx Roboto, "Helvetica Neue", Arial, sans-serif',SQ=0.8,sizes=[0,0];
function setFont(big){if(!sizes[big]){pen.font=FAMILY.replace('%s',100);var a=pen.measureText('H').actualBoundingBoxAscent||72;sizes[big]=Math.round((big?14:11)*100/a*10)/10;}pen.font=FAMILY.replace('%s',sizes[big]);}
var env={js_text:function(p,big,x,y,w,h,al,argb){var t=cstr(p);if(w<=0||h<=0)return;setFont(big);var top=big?10:7,cap=big?14:11;var tw=pen.measureText(t).width*SQ;var tx=al===1?(w-tw)/2:al===2?w-tw:0;pen.clearRect(0,0,W,40);pen.fillStyle='#fff';pen.setTransform(SQ,0,0,1,Math.round(tx),0);pen.fillText(t,0,top+cap);pen.setTransform(1,0,0,1,0,0);var ww=Math.min(w,W),hh=Math.min(h,40),px=pen.getImageData(0,0,ww,hh).data,fb=heap(),b=api.preview_fb();for(var j=top;j<hh;j++)for(var i=0;i<ww;i++){var fx=x+i,fy=y+j;if(fx<0||fx>=W||fy<0||fy>=H)continue;if(px[(j*ww+i)*4+3]>=110)fb[b+fy*W+fx]=argb;}},
js_text_width:function(p,big){setFont(big);return Math.ceil(pen.measureText(cstr(p)).width*SQ);},
js_resource_size:function(id){return fonts[id-1]?fonts[id-1].length:0;},
js_resource_load:function(id,p,n){heap().set(fonts[id-1].subarray(0,n),p);}};
var ready=WebAssembly.instantiate(bytes(D.wasm),{env:env}).then(function(r){api=r.instance.exports;});
function render(spec, settings){
  var t=spec.time;
  api.preview_time(t.now,t.y,t.mon,t.mday,t.wday,t.yday,t.h,t.m,t.s,1,1);
  api.preview_sample(spec.battery!==undefined?spec.battery:80, spec.steps!==undefined?spec.steps:5234); api.preview_init();
  if(spec.weather)api.preview_weather(spec.weather[0],spec.weather[1],spec.weather[2]);
  if(spec.feels!==undefined&&api.preview_feels)api.preview_feels(spec.feels);
  if(spec.rain!==undefined)api.preview_rain(spec.rain);
  if(spec.condition)api.preview_condition(spec.condition);
  if(spec.next)api.preview_next(spec.next[0],spec.next[1],spec.next[2]);
  if(spec.night&&api.preview_sun){var n=spec.time.now;[n+3600,n-3600,n+90000,n+82800].forEach(function(v,i){api.preview_sun(i,v);});}
  if(spec.hr!==undefined&&api.preview_hr)api.preview_hr(spec.hr);
  if(spec.bt!==undefined&&api.preview_bt)api.preview_bt(spec.bt);
  api.preview_begin();
  Object.keys(settings).forEach(function(k){var v=settings[k],str=api.preview_str(),u=heap();
    if(typeof v==='number'){for(var i=0;i<k.length;i++)u[str+i]=k.charCodeAt(i);u[str+k.length]=0;api.preview_add_int(v);}
    else{var s=k+'\\0'+unescape(encodeURIComponent(v))+'\\0';for(var j=0;j<s.length;j++)u[str+j]=s.charCodeAt(j);api.preview_add_str();}});
  api.preview_send();api.preview_draw();
  var c=document.createElement('canvas');c.width=W;c.height=H;var g=c.getContext('2d'),im=g.createImageData(W,H),fb=heap(),b=api.preview_fb();
  for(var i=0;i<W*H;i++){var v=fb[b+i];im.data[i*4]=((v>>4)&3)*85;im.data[i*4+1]=((v>>2)&3)*85;im.data[i*4+2]=(v&3)*85;im.data[i*4+3]=255;}
  g.putImageData(im,0,0);return c.toDataURL();
}
</script>`;
(async () => {
  const b = await chromium.launch();
  const p = await b.newPage(); p.on('console', m => { if (m.text().startsWith('DBG')) console.log(m.text()); });
  const shots = [];
  for (const spec of specs) {
    await p.setContent(page);
    await p.evaluate(() => ready);
    const settings = Object.assign(defaults(), migrate(spec.settings || {}));
    shots.push({ label: spec.label, url: await p.evaluate(([s, st]) => render(s, st), [spec, settings]) });
  }
  let h = '<body style="margin:0;background:#fff;font:14px sans-serif"><div style="display:grid;grid-template-columns:repeat(4,420px);padding:10px">';
  if (process.env.RAW) fs.writeFileSync(process.env.RAW, JSON.stringify(shots));
  for (const s of shots) h += '<div style="margin:6px"><img style="image-rendering:pixelated;width:400px" src="' + s.url + '"><div>' + s.label + '</div></div>';
  const m = await b.newPage({ viewport: { width: 1700, height: 600 } });
  await m.setContent(h);
  await m.screenshot({ path: outPng, fullPage: true });
  await b.close();
  console.log('wrote', outPng);
})();
