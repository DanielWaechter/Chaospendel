'use strict';
const root=new URL(self.registration.scope).pathname;
const prefix=root==='/'?'chaospendel-offline-':'chaospendel:'+root+':';
const CACHE=prefix+'12';
const files=[root,root+'app.js',root+'manifest.webmanifest',root+'icon-192.png',root+'icon-512.png'];
const markers=['<meta name="pendel-version" content="offline-12">','pendel-offline-12'];
// Keine Login-Seiten, Umleitungen, Messdaten oder fremden URLs speichern.
async function valid(response,i){
  return !!response && response.ok && !response.redirected &&
    new URL(response.url).origin===self.location.origin &&
    (i>2 ? response.headers.get('content-type')?.startsWith('image/png') :
      (await response.clone().text()).includes(i===2?'Chaospendel':markers[i]));
}
async function install(){
  const responses=await Promise.all(files.map(path=>fetch(path,{cache:'reload',redirect:'error',credentials:'same-origin'})));
  for(let i=0;i<files.length;i++)if(!await valid(responses[i],i))throw Error('App-Datei fehlt');
  const cache=await caches.open(CACHE);
  await Promise.all(files.map((path,i)=>cache.put(path,responses[i])));
  await self.skipWaiting();
}
self.addEventListener('install',e=>e.waitUntil(install()));
self.addEventListener('activate',e=>e.waitUntil((async()=>{
  for(const key of await caches.keys()){
    if(key.startsWith(prefix)&&key!==CACHE)await caches.delete(key);
  }
  await self.clients.claim();
})()));
async function check(){
  const cache=await caches.open(CACHE);
  for(let i=0;i<files.length;i++){
    if(!await valid(await cache.match(files[i],{ignoreVary:true}),i))
      return new Response('incomplete',{status:503});
  }
  return new Response(markers[1],{headers:{'Cache-Control':'no-store'}});
}
async function serve(path,request){
  const cache=await caches.open(CACHE);
  const saved=await cache.match(path,{ignoreVary:true});
  if(saved)return saved;
  const response=await fetch(request);
  if(await valid(response,files.indexOf(path)))await cache.put(path,response.clone());
  return response;
}
self.addEventListener('fetch',e=>{
  const url=new URL(e.request.url);
  if(e.request.method!=='GET'||url.origin!==self.location.origin||url.search)return;
  if(url.pathname===root+'__pendel_offline_test'){e.respondWith(check());return}
  const path=url.pathname===root+'index.html'?root:url.pathname;
  if(files.includes(path))e.respondWith(serve(path,e.request));
});

