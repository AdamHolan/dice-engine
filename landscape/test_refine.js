const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},document={getElementById(id){
 return controls[id]??={value:'0',getContext(){return this},
 createImageData(w,h){return {data:new Uint8ClampedArray(w*h*4)}},
 putImageData(im){assert(im.data.every((v,k)=>k%4!==3||v===255))},
 fillRect(){},strokeRect(){},arc(){},stroke(){},fill(){},closePath(){},beginPath(){},
 moveTo(){},lineTo(){},fillText(){},strokeText(){},setLineDash(){}};
}};
const script=fs.readFileSync(__dirname+'/refined.html','utf8').split('<script>')[1].split('</script>')[0];
const {survey,pick,read}=new Function('document',script+';return {survey,pick,read}')(document);
assert.match(controls.coords.textContent,/25.75 E · 20.5 S/);
assert.match(controls.status.textContent,/2\/3 dry approaches/);
assert.match(controls.rows.innerHTML,/partial magic/);
for(let k=0;k<4;k++){
 controls.mode.value=k%2;controls.weather.value=k-k%2;controls.mode.onchange();
 for(const i of Object.values(survey.points)){
  pick(i);assert.equal(read(survey.maps[k],i).cells.length,22);
 }
}
console.log('Refined atlas scenarios and candidate controls passed');
