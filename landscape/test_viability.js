const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},document={getElementById(id){
 return controls[id]??={value:'0',getContext(){return this},
 getBoundingClientRect(){return {left:0,top:0,width:404,height:404}},
 fillRect(){},arc(){},stroke(){},beginPath(){},moveTo(){},lineTo(){},setLineDash(){},fillText(){},strokeText(){}};
}};
const html=fs.readFileSync(__dirname+'/viability.html','utf8');
const select=new Function('document',html.split('<script>')[1].split('</script>')[0]+';return selectStep')(document);
assert.match(controls.stats.innerHTML,/99.1%/);
assert.match(controls.route.innerHTML,/5.90 km/);
for(let i=0;i<=8;i++){
 select(i);assert(!controls.rows.innerHTML.includes('NaN'));
}
select(0);assert.match(controls.route.innerHTML,/10.71 km/);
controls.weather.value='1';controls.weather.onchange();
assert.match(controls.route.innerHTML,/15.55 km/);
controls.map.onclick({target:controls.map,clientX:202,clientY:202});
assert.match(controls.readout.textContent,/Great Oak/);
controls.map.onkeydown({key:'ArrowRight',preventDefault(){}});
assert.match(controls.readout.textContent,/25.875 E/);
console.log('Viability atlas interaction checks passed');
