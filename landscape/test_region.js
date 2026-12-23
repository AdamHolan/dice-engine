const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const controls={}, document={getElementById(id){
 return controls[id]??={getContext(){return this},createImageData(w,h){return {data:new Uint8ClampedArray(4*w*h)}},
 putImageData(img){this.img=img.data;assert(this.img.every((v,k)=>k%4!==3||v===255))},
 fillRect(){},fillText(){},beginPath(){},arc(){},stroke(){}};
}};
const env={document,atob,Math,DataView,Uint8Array};
vm.runInNewContext(fs.readFileSync(__dirname+'/region.html','utf8').split('<script>')[1].split('</script>')[0],env);
for(let i=0;i<12;i++){
 assert(controls['c'+i].img);
 if(process.argv[2])fs.writeFileSync(process.argv[2]+'/'+i+'.rgba',controls['c'+i].img);
}
env.show(11);
controls.next.onclick();
assert.equal(controls.title.textContent,'Seed 0');
controls.big.onclick({target:{getBoundingClientRect:()=>({left:0,top:0,width:401,height:401})},clientX:401,clientY:401});
assert.match(controls.readout.innerHTML,/50 km east · 50 km south/);
controls.big.onkeydown({key:'ArrowUp',preventDefault(){}});
assert.match(controls.readout.innerHTML,/49.875 km south/);
for(let j=1;j<5;j++)env.change(j);
controls.back.onclick();
assert(controls.detail.hidden);
env.location={hash:'#7,25,24'};
env.openLocation();
assert.equal(controls.title.textContent,'Seed 7');
assert.match(controls.readout.innerHTML,/25 km east · 24 km south.*13.6 m/);
