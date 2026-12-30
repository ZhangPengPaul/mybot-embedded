const fs=require('node:fs'),assert=require('node:assert/strict');
const html=fs.readFileSync("release/mosaico-preview.html","utf8");
const script=html.split("<script>")[1].split("</script>")[0];
new Function(script);
let [wasm,art]=Array.from(script.matchAll(/data\('([\w+\/=]{1000,})'\)/g),match=>Buffer.from(match[1],"base64"));
assert.deepEqual(art,fs.readFileSync('boards/mosaico/components/board/display/companion.bin'));
const instance=new WebAssembly.Instance(new WebAssembly.Module(wasm),{wasi_snapshot_preview1:{random_get:()=>0}});
const api=instance.exports;
api._initialize();
new Uint8Array(api.memory.buffer,api.art_ptr(),art.length).set(art);
let time=1400;
const change=(page)=>api.change(page,time+=110);
const touch=(x,y)=>{api.touch(time+=81,1,x,y);return api.touch(time+=90,0,x,y)};
// Compare the device renderer and WebAssembly in each language, including the selector.
for(const lang of [0,1]) {
 for(const page of [4,21]) {
  api.reset(1400);api.restore_language(lang);api.change(4,1510);
  if(page===21){api.touch(1700,1,425,45);api.touch(1800,0,425,45)}
  api.render(2809,48,0,16,28);
  const fb=Buffer.from(api.memory.buffer,api.screen_ptr(),480*480*2);
  const name=page+(lang?'-zh':'')+'.rgb';
  const expected=fs.readFileSync(process.argv[2]+'/'+name);
  let diff=0; for(let i=0;i<fb.length;i++)diff+=(fb[i]!=expected[i]);
  console.log("native / WASM RGB565 differing bytes",name,diff,"of",fb.length);
  assert(diff<800);
 }
}
api.reset(time);
change(4);
time=3000;
assert.equal(touch(350,395),0);assert.equal(api.sheet_type(),1);
assert.equal(touch(340,395),2);
change(12);change(7);change(8);
api.render(time+=1500,65,0,16,28);
assert.equal(touch(362,290),5);
assert.equal(touch(440,291),0);assert.equal(api.sheet_type(),4);
assert.equal(touch(216,299),6);assert(api.volume()>65);
assert.equal(touch(390,400),3);
change(10);change(14);change(4);assert.equal(touch(125,396),1);
change(6);api.render(time+=400,0,70,16,28);
assert.equal(touch(240,390),3);
// Exercise the same language control used on the display.
change(4);
assert.equal(api.language(),0);
assert.equal(touch(426,48),0); assert.equal(api.sheet_type(),2);
assert.equal(touch(132,332),0); // already English
assert.equal(touch(348,332),9); assert.equal(api.language(),1);
assert.equal(api.sheet_type(),2);
assert.equal(touch(54,50),0);assert.equal(api.sheet_type(),0);
assert.equal(touch(350,390),0);assert.equal(api.sheet_type(),1);
assert.equal(touch(110,396),0);assert.equal(api.language(),1);
api.reset(time+=80);api.restore_language(1);change(4);
assert.equal(api.language(),1);
touch(426,48);assert.equal(touch(130,332),9);assert.equal(api.language(),0);
touch(54,50);change(15);
assert.equal(touch(376,50),9);assert.equal(api.language(),1);
change(3);assert.equal(touch(376,50),9);assert.equal(api.language(),0);
api.restore_language(255);assert.equal(api.language(),0);
for(let i=0;i<=15;i++){change(i);api.render(time+=500,24,22,16,38);}
console.log("offline preview ready",wasm.length,"bytes",art.length,"bytes");
