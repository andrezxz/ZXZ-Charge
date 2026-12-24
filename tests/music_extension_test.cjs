const fs = require('fs');
const vm = require('vm');
const assert = require('assert');
let syncCallback, response = '', clicks = 0, playing = true, lastBody = '';
const button = { disabled:false, getAttribute:()=>null, click:()=>clicks++ };
const bar = { querySelector:selector => selector.includes('title') ?
  {textContent:'Faixa de teste'} : selector === '.byline' ?
  {textContent:'Artista'} : button };
const sandbox = {
  crypto: {randomUUID:()=> 'tab-test'},
  document: {
    querySelector: selector=>selector==='video' ? {paused:!playing,ended:false} : bar,
    addEventListener:()=>{}
  },
  chrome:{runtime:{sendMessage:async request=>{
    lastBody=request.body;
    return {connected:true,command:response};
  }}},
  setTimeout:callback=>{syncCallback=callback;return 1;},
  clearTimeout:()=>{}
};
vm.runInNewContext(fs.readFileSync('extension/content.js','utf8'),sandbox);
const tick=()=>new Promise(resolve=>setImmediate(resolve));
(async()=>{
  await tick();
  assert(lastBody.includes('Faixa%20de%20teste'));
  response='1\ttoggle';
  await syncCallback(); await tick();
  assert.equal(clicks,1);
  await syncCallback(); await tick();
  assert.equal(clicks,1);
  assert.equal(lastBody.split('\n')[4],'1');
  response='2\tnext';
  await syncCallback(); await tick();
  assert.equal(clicks,2);
  playing=false;
  response='3\tprevious';
  await syncCallback(); await tick();
  assert.equal(clicks,3);
  assert.equal(lastBody.split('\n')[1],'0');
  console.log('PASS extension metadata, playback state, previous/next and duplicate protection');
})().catch(error=>{console.error(error);process.exitCode=1;});
