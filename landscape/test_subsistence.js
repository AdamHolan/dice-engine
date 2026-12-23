const fs=require('node:fs'),assert=require('node:assert/strict');
const controls={},defaults={seed:0,radius:1,area:0,people:85,yield:5,gap:65,shade:30};
const document={getElementById(id){
 return controls[id]??={value:String(defaults[id]??0),checked:true,getContext(){return this},
 createImageData(w,h){return {data:new Uint8ClampedArray(w*h*4)}},
 putImageData(im){assert(im.data.every((v,k)=>k%4!==3||v===255))},
 fillRect(){},strokeText(){},stroke(){},beginPath(){},moveTo(){},lineTo(){},fillText(){}};
}};
const script=fs.readFileSync(__dirname+'/subsistence.html','utf8').split('<script>')[1].split('</script>')[0];
const pick=new Function('document',script+';return pick')(document);
const c=controls;
assert.match(c.result.textContent,/shortfall/);
assert.match(c.rows.innerHTML,/5.27/);
c.radius.value='2';c.radius.onchange();assert.match(c.result.textContent,/surplus/);
c.seed.value='2';c.seed.onchange();assert.match(c.patch.textContent,/30 interior pieces/);
c.area.value='1';c.area.onchange();assert.match(c.rows.innerHTML,/12.00/);
for(let k=0;k<5;k++){pick(k);assert(!c.rows.innerHTML.includes('NaN'))}
c.seed.value='1';c.seed.onchange();pick(0);
assert.match(c.result.textContent,/85.0/);
c.people.value=100;c.people.oninput();assert.match(c.result.textContent,/100.0/);
console.log('Harvest atlas controls and scenario arithmetic passed');
