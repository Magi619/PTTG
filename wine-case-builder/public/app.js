const $ = (id) => document.getElementById(id);
const canvas = $('preview');
const ctx = canvas.getContext('2d');
const imageCache = new Map();
const boundsCache = new WeakMap();
const PREVIEW_SCALE = 3;
const sampleSkus = ['3864325','3843025','4632025','4655422','4540124','4660623','4671223','4718326','4613925','4534123','4108325','4513323','4516824','4614124','2265525'];
let manifest;
let template;
let renderId = 0;
let previewTimer;

const brand = () => $('brand').value;
const scale = () => Number($('resolution').value) || 3;
const skuMap = () => Object.fromEntries(template.slots.map(s => [s.id, $(s.id)?.value.trim() || '']));
const effects = () => ({ shadow: Number($('shadow').value) / 100, angle: Number($('shadow-angle').value), reflection: Number($('reflection').value) / 100 });
const safeName = v => String(v || template.id).trim().replace(/[^A-Za-z0-9._-]+/g, '-') || 'wine-case';

function message(id, value, type = 'info') {
  $(id).textContent = value || '';
  $(id).dataset.kind = type;
}
function busy(id, value, label) {
  const b = $(id);
  if (!b.dataset.label) b.dataset.label = b.textContent;
  b.disabled = value;
  b.textContent = value ? label : b.dataset.label;
}
function save(blob, name) {
  const url = URL.createObjectURL(blob);
  const a = document.createElement('a');
  a.href = url; a.download = name; document.body.append(a); a.click(); a.remove();
  setTimeout(() => URL.revokeObjectURL(url), 30000);
}
function toBlob(c) {
  return new Promise((resolve, reject) => c.toBlob(b => b ? resolve(b) : reject(new Error('PNG export failed.')), 'image/png'));
}
function productUrl(sku) {
  return `/api/bottle-image?${new URLSearchParams({ brandAbbreviation: brand(), sku })}`;
}
function getImage(sku) {
  const key = `${brand()}:${sku}`;
  if (!imageCache.has(key)) imageCache.set(key, new Promise((resolve, reject) => {
    const image = new Image();
    image.onload = () => resolve(image);
    image.onerror = () => { imageCache.delete(key); reject(new Error(`Product image not found for SKU ${sku}.`)); };
    image.src = productUrl(sku);
  }));
  return imageCache.get(key);
}
function getBounds(image) {
  if (boundsCache.has(image)) return boundsCache.get(image);
  const w = image.naturalWidth, h = image.naturalHeight;
  if (!w || !h || w > 6000 || h > 6000) throw new Error('Product image dimensions are not supported.');
  const c = document.createElement('canvas'); c.width = w; c.height = h;
  const x = c.getContext('2d', { willReadFrequently: true }); x.drawImage(image, 0, 0);
  const p = x.getImageData(0, 0, w, h).data;
  let l=w,t=h,r=-1,b=-1;
  for (let y=0;y<h;y++) for (let xx=0;xx<w;xx++) if (p[(y*w+xx)*4+3] > 8) { l=Math.min(l,xx); r=Math.max(r,xx); t=Math.min(t,y); b=Math.max(b,y); }
  const bounds = r < l || b < t ? {x:0,y:0,width:w,height:h} : {x:l,y:t,width:r-l+1,height:b-t+1};
  boundsCache.set(image,bounds); return bounds;
}
function makeLayer(slot, image, factor, fx) {
  const crop = getBounds(image), h = Math.round(slot.height*factor), w = Math.max(1,Math.round(crop.width*h/crop.height));
  const reflectH = fx.reflection ? Math.round(h*.24*fx.reflection) : 0;
  const pad = fx.shadow ? Math.max(4,Math.round(h*.045)) : 0;
  const c = document.createElement('canvas'); c.width=w+pad*2; c.height=h+reflectH+pad*2;
  const x=c.getContext('2d'); x.imageSmoothingEnabled=true; x.imageSmoothingQuality='high';
  if (fx.shadow) {
    const a=fx.angle*Math.PI/180;
    x.save(); x.globalAlpha=fx.shadow*.55; x.filter=`blur(${Math.max(2,h*.012)}px)`; x.fillStyle='#111820';
    x.beginPath(); x.ellipse(pad+w/2+Math.sin(a)*h*.045,pad+h, w*(.34+fx.shadow*.17), Math.max(4,h*(.015+fx.shadow*.018)),0,0,Math.PI*2); x.fill(); x.restore();
  }
  x.drawImage(image,crop.x,crop.y,crop.width,crop.height,pad,pad,w,h);
  if (reflectH) {
    const r=document.createElement('canvas'); r.width=w; r.height=reflectH; const rx=r.getContext('2d');
    rx.save(); rx.translate(0,reflectH-1); rx.scale(1,-1);
    const sh=Math.max(1,Math.round(crop.height*reflectH/h));
    rx.drawImage(image,crop.x,crop.y+crop.height-sh,crop.width,sh,0,0,w,reflectH); rx.restore();
    rx.globalCompositeOperation='destination-in'; const g=rx.createLinearGradient(0,0,0,reflectH);
    g.addColorStop(0,`rgba(0,0,0,${fx.reflection*.36})`); g.addColorStop(1,'rgba(0,0,0,0)'); rx.fillStyle=g; rx.fillRect(0,0,w,reflectH);
    x.drawImage(r,pad,pad+h);
  }
  return { canvas:c, left:Math.round(slot.x*factor-pad+(slot.width*factor-w)/2), top:Math.round(slot.y*factor-pad), image };
}
async function makeArtwork(factor, includeBg=false, id=renderId) {
  const out=document.createElement('canvas'); out.width=Math.round(manifest.canvas.width*factor); out.height=Math.round(manifest.canvas.height*factor);
  const ox=out.getContext('2d'); if(includeBg){ox.fillStyle='#f8f5ef';ox.fillRect(0,0,out.width,out.height);}
  const fx=effects(), skus=skuMap(), layers=[], failed=[];
  for (const slot of [...template.slots].sort((a,b)=>a.zIndex-b.zIndex)) {
    const sku=skus[slot.id]; if(!sku) continue;
    try { const im=await getImage(sku); if(id!==renderId) throw new Error('cancelled'); const layer=makeLayer(slot,im,factor,fx); layers.push({slot,sku,...layer}); ox.drawImage(layer.canvas,layer.left,layer.top); }
    catch(e){ if(e.message==='cancelled') throw e; failed.push(e.message); }
  }
  if (id!==renderId) throw new Error('The case changed during rendering. Please try again.');
  return {canvas:out,layers,failed};
}
function schedulePreview(){ clearTimeout(previewTimer); previewTimer=setTimeout(drawPreview,120); }
async function drawPreview(){
  const id=++renderId; ctx.clearRect(0,0,canvas.width,canvas.height);
  if($('preview-background').checked){ctx.fillStyle='#f8f5ef';ctx.fillRect(0,0,canvas.width,canvas.height);}
  const count=Object.values(skuMap()).filter(Boolean).length; $('empty-preview').hidden=!!count;
  if(!count){$('image-quality-note').textContent='Enter product SKUs to load the original bottle artwork.';return;}
  $('image-quality-note').textContent='Loading original product images…';
  try {
    const result=await makeArtwork(PREVIEW_SCALE,$('preview-background').checked,id);
    ctx.drawImage(result.canvas,0,0);
    const minSource=Math.min(...result.layers.map(l=>l.image.naturalHeight));
    const target=Math.max(...result.layers.map(l=>Math.round(l.slot.height*scale())));
    const quality=$('image-quality-note');
    quality.classList.toggle('quality-warning',minSource<target);
    quality.textContent = minSource < target
      ? `Source image minimum side ${minSource}px · selected ${scale()}× export needs up to ${target}px — this export will upscale the source and cannot add missing detail.`
      : 'Source pixels are sufficient.';
    if (result.failed.length) message('bom-message',result.failed.join(' '),'error');
    else message('bom-message','');
  } catch(e) { if(e.message!=='The case changed during rendering. Please try again.') message('bom-message',e.message,'error'); }
}
function setTemplate(t,keep=true){
  const old=keep?skuMap():{}; template=t; $('bottle-inputs').innerHTML='';
  t.slots.forEach(s=>{
    const d=document.createElement('div');d.className='bottle-field';
    const l=document.createElement('label');l.htmlFor=s.id;l.textContent=s.label;
    const i=document.createElement('input');i.id=s.id;i.name=s.id;i.placeholder='SKU / item code';i.autocomplete='off';i.value=old[s.id]||'';
    i.addEventListener('input',schedulePreview);d.append(l,i);$('bottle-inputs').append(d);
  });
  $('preview-title').textContent=t.label;
  $('preview-count').textContent=`${t.bottleCount} ${t.bottleCount===1?'BOTTLE':'BOTTLES'}`;
  $('preview-size').textContent=`${manifest.canvas.width} × ${manifest.canvas.height} PX TEMPLATE`;
  $('template-summary').textContent=`${t.bottleCount} independent bottle slots · ${t.sourcePsd}`;
  canvas.width=manifest.canvas.width*PREVIEW_SCALE;canvas.height=manifest.canvas.height*PREVIEW_SCALE;schedulePreview();
}
async function exportPng(){
  busy('download-png',true,'Rendering PNG…');
  try{const f=scale(),r=await makeArtwork(f,false);if(r.failed.length)throw new Error(r.failed.join(' '));if(!r.layers.length)throw new Error('Enter at least one bottle SKU.');save(await toBlob(r.canvas),`${safeName($('bom').value)}-${f}x.png`);message('export-message',`PNG exported: ${r.canvas.width} × ${r.canvas.height}px.`,'success');}
  catch(e){message('export-message',e.message,'error');}finally{busy('download-png',false);}
}
async function exportWeb(){
  busy('download-web',true,'Rendering web sizes…');
  try{if(!Object.values(skuMap()).some(Boolean))throw new Error('Enter at least one bottle SKU.');const ratio=manifest.canvas.height/manifest.canvas.width;
    for(const w of [1200,1800]){const r=await makeArtwork(w/manifest.canvas.width,false);if(r.failed.length)throw new Error(r.failed.join(' '));save(await toBlob(r.canvas),`${safeName($('bom').value)}-web-${w}w.png`);await new Promise(ok=>setTimeout(ok,200));}
    message('export-message',`Web PNGs exported at 1200 × ${Math.round(1200*ratio)} and 1800 × ${Math.round(1800*ratio)}px.`,'success');
  }catch(e){message('export-message',e.message,'error');}finally{busy('download-web',false);}
}
async function exportPsd(){
  busy('download-psd',true,'Building layered PSD…');
  try{const f=scale(),r=await makeArtwork(f,false);if(r.failed.length)throw new Error(r.failed.join(' '));if(!r.layers.length)throw new Error('Enter at least one bottle SKU.');
    const layers=r.layers.map(l=>({name:`${l.slot.label} — ${l.sku}`,left:l.left,top:l.top,png:l.canvas.toDataURL('image/png').split(',')[1]}));
    const res=await fetch('/api/render-case-psd',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({width:r.canvas.width,height:r.canvas.height,filename:safeName($('bom').value),layers})});
    if(!res.ok){const err=await res.json().catch(()=>({}));throw new Error(err.error||'PSD export failed.');}
    save(await res.blob(),`${safeName($('bom').value)}-${f}x-layered.psd`);message('export-message',`PSD exported with ${layers.length} separate bottle layers.`,'success');
  }catch(e){message('export-message',e.message,'error');}finally{busy('download-psd',false);}
}
async function exportAi(){
  busy('download-ai',true,'Preparing bottle images…');
  try{const skus=Object.values(skuMap()).filter(Boolean);if(!skus.length)throw new Error('Enter at least one bottle SKU.');
    for(const sku of [...new Set(skus)]){const im=await getImage(sku);const c=document.createElement('canvas');c.width=im.naturalWidth;c.height=im.naturalHeight;c.getContext('2d').drawImage(im,0,0);save(await toBlob(c),`${safeName(sku)}.png`);await new Promise(ok=>setTimeout(ok,150));}
    message('export-message',`${new Set(skus).size} original product image(s) downloaded.`,'success');
  }catch(e){message('export-message',e.message,'error');}finally{busy('download-ai',false);}
}
async function buildBom(){
  const bom=$('bom').value.trim();if(!/^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/.test(bom)){message('bom-message','Enter a valid BOM / case item code.','error');return;}
  busy('build-case',true,'Loading BOM…');
  try{const res=await fetch(`/api/product-case/${brand()}/${encodeURIComponent(bom)}`);const data=await res.json().catch(()=>({}));if(!res.ok)throw new Error(data.error||`BOM lookup failed (${res.status}).`);
    const items=data?.response?.contentProducts||data?.contentProducts||data?.products||[];const codes=items.map(x=>x?.referencedProduct?.itemCode||x?.itemCode||x?.sku||'').filter(Boolean);if(!codes.length)throw new Error(`No bottle SKUs returned for BOM ${bom}.`);
    template.slots.forEach((s,i)=>{if($(s.id))$(s.id).value=codes[i]||'';});schedulePreview();message('bom-message',`Loaded ${Math.min(codes.length,template.bottleCount)} SKUs.`,'success');
  }catch(e){message('bom-message',e.message,'error');}finally{busy('build-case',false);}
}
async function init(){
  const res=await fetch('/templates.json',{cache:'no-store'});if(!res.ok)throw new Error('Could not load the eight PSD layouts.');manifest=await res.json();
  const select=$('template');manifest.templates.forEach(t=>{const o=document.createElement('option');o.value=t.id;o.textContent=t.label;select.append(o);});
  setTemplate(manifest.templates[0],false);select.addEventListener('change',()=>setTemplate(manifest.templates.find(t=>t.id===select.value)));
  $('brand').addEventListener('change',()=>{imageCache.clear();schedulePreview();});$('preview-background').addEventListener('change',schedulePreview);
  $('sample-skus').addEventListener('click',()=>{template.slots.forEach((s,i)=>{if($(s.id))$(s.id).value=sampleSkus[i%sampleSkus.length];});schedulePreview();});
  $('build-case').addEventListener('click',buildBom);$('download-png').addEventListener('click',exportPng);$('download-psd').addEventListener('click',exportPsd);$('download-web').addEventListener('click',exportWeb);$('download-ai').addEventListener('click',exportAi);
  $('shadow').addEventListener('input',()=>{$('shadow-value').value=`${$('shadow').value}%`;schedulePreview();});
  $('shadow-angle').addEventListener('input',()=>{$('shadow-angle-value').value=`${$('shadow-angle').value}°`;schedulePreview();});
  $('reflection').addEventListener('input',()=>{$('reflection-value').value=`${$('reflection').value}%`;schedulePreview();});
  const health=await fetch('/api/health').then(r=>r.json()).catch(()=>null);$('service-status').textContent=health?.ok?'Ready · 8 supplied PSD layouts':'Preview ready';
}
init().catch(e=>{$('service-status').textContent='Could not initialise';message('export-message',e.message,'error');});
