const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},document={getElementById(id){
 return controls[id]??={value:id==='mode'?'1':'0',getContext(){return this},
 createImageData(w,h){return {data:new Uint8ClampedArray(w*h*4)}},
 putImageData(im){assert(im.data.every((v,k)=>k%4!==3||v===255))},
 getBoundingClientRect(){return {left:0,top:0,width:401,height:401}},
 fillRect(){},strokeRect(){},arc(){},stroke(){},fill(){},closePath(){},beginPath(){},
 moveTo(){},lineTo(){},fillText(){},strokeText(){}};
}};
const script=fs.readFileSync(__dirname+'/founding.html','utf8').split('<script>')[1].split('</script>')[0];
const {survey,pick,read}=new Function('document',script+';return {survey,pick,read}')(document);
const c=controls;
assert.match(c.coords.textContent,/24.375 E · 25.5 S/);
assert.match(c.rows.innerHTML,/7 of 7/);
for(let k=0;k<4;k++){
 const m=survey.maps[k];
 c.mode.value=k%2;c.weather.value=k-k%2;c.mode.onchange();
 pick(m.best);
 assert.match(c.status.textContent,/points/);
 let count=0;
 for(let i=0;i<401*401;i++)if(m.view.getUint16(m.start[i],true))count++;
 assert.equal(count,m.count);
 assert.equal(read(m,m.best).cells.length,22);
}
pick(survey.points.A);
assert.match(c.rows.innerHTML,/54.27/);
c.close.onclick({clientX:200,clientY:200});
assert.match(c.terrain.href,/#7,25,24/);
c.region.onclick({clientX:401,clientY:401});
c.close.onkeydown({key:'ArrowLeft',preventDefault(){}});
assert.match(c.coords.textContent,/49.875 E · 50 S/);
console.log('Founding atlas controls, records and raster checks passed');
