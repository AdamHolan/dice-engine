// Optional Node smoke test. Run the atlas script with an in-memory canvas stub.
const fs=require('node:fs'), vm=require('node:vm'), assert=require('node:assert/strict');
const html=fs.readFileSync(__dirname+'/atlas.html','utf8');
const controls={};
const context={
  createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),
  putImageData:image=>{assert(image.data.every((v,k)=>k%4!==3||v===255))},
  drawImage(){},fillRect(){},beginPath(){},arc(){},fill(){},stroke(){},lineTo(){},moveTo(){},fillText(){}
};
const document={
  createElement:()=>({getContext:()=>context}),
  getElementById:id=>controls[id]??={value:id==='layer'?'-1':'0',checked:true,getContext:()=>context,
      getBoundingClientRect:()=>({left:0,top:0,width:160,height:128})}
};
vm.runInNewContext(html.split('<script>')[1].split('</script>')[0],{atob,document});
const {map,layer,seed}=controls;
for(let i=0;i<4;i++){
  seed.value=String(i);seed.onchange();
  map.onclick({clientX:160,clientY:128});
  assert.match(controls.coords.textContent,/1600 m east · 1280 m south/);
  map.onkeydown({key:'ArrowLeft',preventDefault(){}});
  assert.match(controls.coords.textContent,/1590 m east/);
  assert(!controls.details.innerHTML.includes('NaN'));
}
for(const match of layer.innerHTML.matchAll(/value="(-?\d+)"/g)){
  layer.value=match[1];layer.onchange();
  assert(controls.help.textContent);
}
console.log('Atlas controls and raster checks passed');
