"use strict";
const $=s=>document.querySelector(s);
const names=['Tempo weiss','Tempo Farbe','Lichtpendel','Puls weiss','Puls Farbe','Komet','Polarlicht','Liquid Light','Schall weiss','Schall Regenbogen','Regenbogen-Kreis'];
const marks=[
'M12 2v3m0 14v3M2 12h3m14 0h3M5 5l2 2m10 10 2 2M5 19l2-2M17 7l2-2M16 12a4 4 0 1 1-8 0 4 4 0 1 1 8 0',
'M2 17a10 10 0 0 1 20 0M6 17a6 6 0 0 1 12 0M10 17a2 2 0 0 1 4 0',
'M8 3h8M12 3 7 15m3 2a3 3 0 1 1-6 0 3 3 0 0 1 6 0M13 20q6-1 8-7',
'M2 12h4l3-8 5 16 3-8h5',
'M2 12q5-14 10 0t10 0M2 16q5-14 10 0t10 0',
'M3 10l7-7M12 10l8-8M14 15l7-7M11 17a4 4 0 1 1-8 0 4 4 0 1 1 8 0',
'M2 17 5 7l3 11 4-15 3 16 4-13 3 9',
'M2 10q5-5 10 0t10 0M2 16q5-5 10 0t10 0',
'M3 10v4m4-8v12m5-16v20m5-15v10m4-7v4',
'M2 17a10 10 0 0 1 20 0M6 17a6 6 0 0 1 12 0M10 16v3m4-3v3m-2-6v9',
'M12 2a10 10 0 1 0 .01 0M12 12l6-6M12 9v6m-3-3h6'];
const hues=['#f4faff','#ffb582','#a9caff','#e8eefa','#ef9ed2','#ffcb78','#77efc5','#75cafb','#ffffff','#ffacde','#7de8d0'];
let systemSupported=false,action=0,systemMessage="";
let audioSupported=false,circleSupported=false;
const slider=$('#light'), connect=$('#connect');
let mode=1,level=6,online=false,opening=false,device,rx,tx,poll,buffer='',pending=null,actual=0,goal=null,requested=null,busy=false,last=0;
let settings=null,supported=false,sleepSupported=false;
const decimal=n=>n.toLocaleString('de-CH',{maximumFractionDigits:2});
function control(id,initial,base,format){
 const el=$('#'+id),minus=el.previousElementSibling,plus=el.nextElementSibling;
 const max=Number(el.max);
 const c={value:initial,target:null,base,reset(){c.value=initial;c.target=null},sync(n){
  if(n===c.target)c.target=null;
  c.value=c.target??n;
 },draw(){
  el.value=c.value;el.style.setProperty('--fill',(c.value-1)*100/(max-1)+'%');
  const label=format(c.value);
  $('output[for="'+id+'"]').textContent=label;el.setAttribute('aria-valuetext',label);
  el.disabled=online&&!(id==='sleep'?sleepSupported:supported);
  minus.disabled=el.disabled||c.value<=1;plus.disabled=el.disabled||c.value>=max;
 }};
 function change(n){
  c.value=Math.max(1,Math.min(max,n));render();
  if(online){c.target=c.value;pump()}
 }
 minus.onclick=()=>change(c.value-1);plus.onclick=()=>change(c.value+1);
 el.oninput=()=>change(+el.value);
 return c;
}
const after=control('delay',2,128,n=>n*5+' s'),speed=control('speed',4,144,n=>decimal(n/4)+'×');
const sleepTimer=control('sleep',5,160,n=>n+' min');
const buttons=names.map((name,i)=>{
 const b=document.createElement('button');b.style.setProperty('--c',hues[i]);
 b.innerHTML='<svg viewBox="0 0 24 24" aria-hidden="true"><path d="'+marks[i]+'"/></svg>'+name;
 b.onclick=()=>{if(!online){mode=i+1;render()}else{requested=i+1;pump()}};
 $('.grid').append(b);return b;
});
function systemView(){
 const ready=online&&systemSupported&&!action;
 $('#restart').disabled=$('#standby').disabled=!ready;
 $('#systemNote').textContent=systemMessage||(action?'Befehl wird gesendet …':
  !online?'Verbinde das Pendel für Neustart und Standby.':
  !systemSupported?'Für diese Funktionen benötigt das Pendel die neue Firmware.':
  'Standby erhält den Akkuverlauf. Ein Neustart löscht ihn und setzt die Regler zurück. Zum Aufwecken das Pendel bewegen.');
}
function systemCommand(code){
 if(!online||!systemSupported||action)return;
 if(code===193&&!window.confirm('Pendel neu starten? Der Akkuverlauf wird gelöscht und alle Regler werden auf die Standardwerte zurückgesetzt.'))return;
 systemMessage='';action=code;systemView();pump();
}
$('#restart').onclick=()=>systemCommand(193);
$('#standby').onclick=()=>systemCommand(192);
function render(){
 systemView();
 $('h2').textContent=names[mode-1];
 $('#caption').textContent=(online?'Modus ':'Vorschau · ')+String(mode).padStart(2,'0')+' / '+names.length;
 buttons.forEach((b,i)=>{
  b.setAttribute('aria-pressed',i+1===mode);
  b.disabled=online&&(i===10?!circleSupported:i>=8&&!audioSupported);
 });
 $('#audioHint').hidden=mode<9&&(!online||circleSupported||!supported);
 $('#audioHint').textContent=mode===11?'Die Farbe folgt der Pendelrichtung. Die Vorschau simuliert eine Schwingung in der senkrechten Ebene.':
  mode<9?'Für '+(audioSupported?'':'die Schallmodi und ')+'Regenbogen-Kreis ist ein Firmware-Update erforderlich.':
  'Je lauter, desto heller. '+(mode===10?'Der Farbton wechselt von Violett bis Rot. ':'')+
  (online&&!circleSupported?'Das XIAO-Mikrofon misst den Pegel.':'Das Mikrofon passt die Empfindlichkeit an die Umgebung an.');
 slider.value=level;slider.style.setProperty('--fill',100*(level-1)/7+'%');
 $('output').textContent=(level*12.5).toLocaleString('de-CH')+' %';
 $('#minus').disabled=level<=1;$('#plus').disabled=level>=8;
 after.draw();speed.draw();sleepTimer.draw();
 $('#sleepInfo').textContent=online&&supported&&!sleepSupported?'Für diesen Regler ist das Firmware-Update erforderlich.':'Nur Bewegung weckt das Pendel und startet die Ruhezeit neu. Im Ruhemodus sind Ring, Mikrofon und Bluetooth aus.';
 if(online&&supported&&!sleepSupported)$('output[for="sleep"]').textContent='–';
 $('#timing').textContent=mode===11?'Die Ausrichtung bestimmt die Farbe. Der Temporegler gilt für die Modi 3–8.':mode>=9?'Das Mikrofon steuert diesen Effekt. Der Temporegler gilt für die Modi 3–8.':online&&!supported?'Warte auf die Reglerwerte der Firmware …':
  mode<=2?'Hier bestimmt die Bewegung das Tempo. Der Regler gilt für die Modi 3–8.':
  mode===4||mode===5?'Ein Puls dauert '+decimal(20/speed.value)+' Sekunden.':'Das Tempo gilt für die Modi 3–8.';
 $('#connect span').textContent=opening?'Abbrechen':online?'Trennen':'Verbinden';
 connect.classList.toggle('live',online);
 $('#state').textContent=opening?'Gerät auswählen':online?'Verbunden · Bluetooth':'Nicht verbunden';
}
function adjust(n){
 level=Math.max(1,Math.min(8,n));render();
 if(online){goal=level;pump()}
}
$('#minus').onclick=()=>adjust(level-1);$('#plus').onclick=()=>adjust(level+1);
slider.oninput=()=>adjust(+slider.value);
let batteryTime=0,reading=null;
// Nur eine Momentaufnahme vom XIAO anzeigen. Keine lokale Messreihe anlegen.
const minute=60000;
let trace=[],transfer=null,nextRead=0,waitingHistory=false;
let windowHours=24,fullRead=true,asOf=0;
const codes='ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
const timeLabel=t=>new Date(t).toLocaleTimeString('de-CH',{hour:'2-digit',minute:'2-digit'});
for(const b of document.querySelectorAll('[data-hours]'))b.onclick=()=>{
 windowHours=Number(b.dataset.hours);
 for(const el of document.querySelectorAll('[data-hours]'))el.setAttribute('aria-pressed',el===b);
 drawVoltage(asOf||Date.now());
};
$('#csv').onclick=()=>{
 if(!trace.length)return;
 const data=['Zeit_UTC_ca;Spannung_mV;Signal',...trace.map(p=>new Date(p.time).toISOString()+';'+p.mv+';'+['Akku','Ladesignal','Extern_inaktiv','Unklar'][p.state])];
 const a=document.createElement('a');
 a.href=URL.createObjectURL(new Blob([data.join('\r\n')],{type:'text/csv;charset=utf-8'}));
 a.download='Pendel-'+new Date(asOf).toISOString().slice(0,16).replace(':','-')+'.csv';
 document.body.append(a);a.click();a.remove();setTimeout(()=>URL.revokeObjectURL(a.href),30000);
};
function forgetHistory(){
 trace=[];transfer=null;nextRead=0;fullRead=true;asOf=0;drawVoltage(Date.now());
}
function moduleLine(line){
 if(!waitingHistory||!$('#attached').checked)return;
 const header=line.match(/^H:(\d+)$/);
 if(header){
  transfer={count:+header[1],time:Date.now(),rows:[]};
  return;
 }
 if(!transfer)return;
 const {count,time,rows}=transfer;
 if(line.startsWith('@')){
  if(!/^@[0-9A-F]{3}([A-Za-z0-9_-]{5}){1,3}$/.test(line)||parseInt(line.slice(1,4),16)!==rows.length)return;
  for(let i=4;i<line.length;i+=5){
   let bits=0;
   for(const ch of line.slice(i,i+5))bits=64*bits+codes.indexOf(ch);
   const age=bits>>>13,stamp=time-age*1000;
   if(age>86400||rows.length>=1442||(rows.length&&stamp<=rows.at(-1).time))return;
   rows.push({time:stamp,mv:3000+(bits&2047),state:(bits>>>11)&3});
  }
  if(rows.length%30===0)$('#trendNote').textContent='Abruf · '+rows.length+' von '+count;
  return;
 }
 const row=line.match(/^H(\d+),(\d+),(\d+),([0-3])$/);
 if(row&&+row[1]===rows.length+1&&+row[2]<=3600&&rows.length<62){
  const stamp=time-1000*Number(row[2]);
  if(!rows.length||stamp>rows.at(-1).time)rows.push({time:stamp,mv:+row[3],state:+row[4]});
 }
 if(line!=='H.')return;
 const ok=rows.length===count&&rows.at(-1)?.time===time;
 if(ok){
  const older=fullRead?[]:trace.filter(p=>p.time>=time-86400000&&p.time<rows[0].time-10000);
  trace=older.concat(rows.filter(p=>p.mv>=3000&&p.mv<=4250));
  asOf=time;fullRead=false;
  trace.forEach((p,i)=>p.gap=!i||p.time-trace[i-1].time>75000);
  drawVoltage(time);
 }
 transfer=null;
 if(pending)pending(ok);
}
function voltageSlope(points){
 if(points.length<2)return null;
 const start=points[0].time;
 if(points.at(-1).time-start<5*minute)return null;
 // Lineare Regression auf echten Zeitstempeln, auch bei unregelmaessiger Abtastung.
 let x=0,y=0,xx=0,xy=0;
 for(const p of points){
  const t=(p.time-start)/(60*minute);
  x+=t;y+=p.mv;xx+=t*t;xy+=t*p.mv;
 }
 return Math.round((xy-x*y/points.length)/(xx-x*x/points.length));
}
function drawVoltage(now){
 const view=trace.filter(p=>p.time>=now-windowHours*60*minute);
 $('#csv').disabled=!trace.length;
 $('#extent').textContent='';
 const svg=$('#plot'),rate=$('#rate'),note=$('#trendNote');
 svg.toggleAttribute('hidden',!view.length);
 rate.textContent='– mV/h';rate.classList.remove('down');
 if(!view.length){
  note.textContent=!$('#attached').checked?'BAT-Anschluss nicht bestätigt.':online?'Warte auf gültige Modulwerte.':'Zum Auslesen das Pendel verbinden.';
  return;
 }
 const lastPoint=view.at(-1);
 let from=view.length-1;
 while(from>0&&!view[from].gap&&view[from-1].state===lastPoint.state&&lastPoint.time-view[from-1].time<=60*minute)from--;
 const span=(lastPoint.time-view[from].time)/minute;
 const slope=voltageSlope(view.slice(from));
 if(slope!==null){
  rate.textContent=(slope>0?'+':'')+slope+' mV/h';
  rate.classList.toggle('down',slope<0);
 }
 const width=Math.min(windowHours*60,Math.max(5,Math.ceil((now-view[0].time)/(5*minute))*5));
 const values=view.map(p=>p.mv),min=Math.min(...values),max=Math.max(...values);
 const step=Math.max(10,Math.ceil((max-min+6)/30)*10);
 const low=Math.floor((min+max-3*step)/2);
 const x=p=>316-262*(now-p.time)/(width*minute);
 const y=v=>100-(v-low)*28/step;
 const volt=v=>(v/1000).toFixed(3).replace('.',',');
 let markup='';
 for(let i=0;i<=3;i++){
  const v=low+i*step,h=y(v);
  markup+='<text x="0" y="'+(h+4)+'">'+volt(v)+' V</text><path stroke="#304054" d="M54 '+h+'H316"/>';
 }
 $('#extent').textContent='Min. '+volt(min)+' V · Max. '+volt(max)+' V';
 for(const [pos,label,anchor] of [[54,timeLabel(now-width*minute),'start'],[185,timeLabel(now-width*minute/2),'middle'],[316,timeLabel(now),'end']])
  markup+='<text y="123" text-anchor="'+anchor+'" x="'+pos+'">'+label+'</text>';
 let path='';
 for(const [i,p] of view.entries()){
  const px=x(p).toFixed(2),py=y(p.mv).toFixed(2);
  path+=(!i||p.gap?'M':'L')+px+' '+py;
  if(!i||p.gap||p.state!==view[i-1].state)
   markup+='<circle cx="'+px+'" cy="'+py+'" r="2.6" fill="#85eed4"/>';
 }
 svg.innerHTML=markup+'<path fill="none" stroke="#85eed4" stroke-width="1.8" d="'+path+'"/><circle fill="#85eed4" cx="'+x(lastPoint)+'" cy="'+y(lastPoint.mv)+'" r="3.6"/>';
 svg.setAttribute('aria-label','Spannung der letzten '+width+' Minuten von '+volt(min)+' bis '+volt(max)+' Volt. Letzter Wert '+volt(lastPoint.mv)+' Volt.');
 note.textContent=slope===null?'Trend nach 5 min · noch '+Math.ceil(5-span)+' min messen':
  'Trend über '+Math.floor(span)+' min · '+(slope>0?'Spannung steigt':slope<0?'Spannung sinkt':'Spannung stabil');
}
// Grobe 1S-Kennlinie in mV, keine gemessene Entladekurve des einzelnen Akkus.
const curve=[[3300,0],[3400,5],[3550,10],[3650,20],[3700,30],[3770,45],[3850,60],[3950,75],[4100,90],[4200,100]];
function capacity(mv){
 if(mv<=curve[0][0])return 0;
 for(let i=1;i<curve.length;i++){
  const [x,y]=curve[i],[a,b]=curve[i-1];
  if(mv<=x)return 20*(b+(y-b)*(mv-a)/(x-a));
 }
 return 2000;
}
function duration(hours){
 if(hours<0.25)return '< 15 min';
 const minutes=hours<3?Math.round(hours*4)*15:Math.round(hours)*60;
 return '≈ '+[minutes>=60?Math.floor(minutes/60)+' h':'',minutes%60?minutes%60+' min':''].filter(Boolean).join(' ');
}
function clearTimes(msg){
 $('#runtime').textContent=$('#filltime').textContent='–';
 $('#forecast').textContent=msg;
}
function forecast(current,led,locked,vbus){
 if(!reading||!$('#attached').checked)return;
 const {mv,charging}=reading,now=Date.now(),active=charging==='laedt';
 if(mv<3000||mv>4250||vbus<0||charging==='unbekannt'||(active&&!vbus))
  return clearTimes('Messwerte unklar. BAT-Anschluss prüfen.');
 const state=active?1:vbus?2:0;
 let firstIndex=trace.length;
 while(firstIndex&&trace[firstIndex-1].state===state){
  if(trace[--firstIndex].gap)break;
 }
 // Nach einem grossen Spannungssprung oder veralteten Daten nicht mischen.
 const recent=trace.at(-1);
 const samples=recent&&now-recent.time<90000&&Math.abs(recent.mv-mv)<100
  ?trace.slice(firstIndex).filter(p=>p.time>=now-60*minute):[];
 samples.push({time:now,mv});
 const mean=arr=>arr.reduce((sum,s)=>sum+s.mv,0)/arr.length;
 const voltage=mean(samples.filter(s=>now-s.time<=120000));
 const remaining=capacity(voltage);
 // Die Laufzeit bezieht sich auf den Betrieb nach Trennung vom Ladegerät.
 const load=15+led*5000/(voltage*.85);
 let use=load,net=current-load,trend=false;
 const span=(samples.at(-1).time-samples[0].time)/3600000;
 if(span>=.5&&samples.length>=30){
  const first=mean(samples.filter(s=>s.time-samples[0].time<=120000));
  const rate=(remaining-capacity(first))/span;
  if(Math.abs(voltage-first)>=10){
   if(!vbus&&rate<0){use=.7*load+.3*Math.min(2*load,Math.max(.5*load,-rate));trend=true}
   if(active&&current===100&&net>0&&rate>0){net=.7*net+.3*Math.min(current,Math.max(.5*net,rate));trend=true}
  }
 }
 $('#runtime').textContent=locked?'Gesperrt':remaining<=200?'Kurz vor Aus':duration((remaining-200)/use);
 let fill='–',info=trend?'Mit Spannungstrend':'Grobe Schätzung';
 if(active&&current===100){
  if(net<=0){fill='Offen';info+=' · LED-Last reduzieren'}
  else if(voltage>=4180){fill='Endphase';info+=' · Restzeit unklar'}
  else{
   const hours=(2000-remaining)/net+Math.min(1,(2000-remaining)/200);
   fill=duration(hours);
   info+=hours>=10?' · Ladetimer kann vorher abschalten.':' · bei durchgehender Ladung';
  }
 }else if(active)info+=' · Ladestrom unbekannt';
 else if(vbus)info+=' · kein aktives Ladesignal';
 else info+=' · im Akkubetrieb';
 $('#filltime').textContent=fill;$('#forecast').textContent=info;
}
$('#attached').onchange=()=>{forgetHistory();battery(0);if(waitingHistory&&pending)pending();if(online)pump()};
function battery(mv,charging){
 if(!$('#attached').checked)mv=0;
 reading=mv?{mv,charging}:null;
 if(!mv)clearTimes(!$('#attached').checked?'Nur bestätigen, wenn der Akku am XIAO angeschlossen ist. Am FIT0471 allein ist keine Messung möglich.':online?'Warte auf Akkudaten …':'Zum Schätzen das Pendel verbinden.');
 batteryTime=mv?Date.now():0;
 const n=mv?1+[3600,3700,3770,3850,3950,4100].filter(k=>mv>=k).length:0;
 $('#volt').textContent=mv?(mv/1000).toFixed(2).replace('.',',')+' V':'–,–– V';
 $('#charge').textContent=mv?(charging==='laedt'?'Ladesignal aktiv':charging==='inaktiv'?'Keine Ladung':'Status unklar'):'Akku';
 $('#stage').textContent=(n||'–')+' von 7';
 document.querySelectorAll('.segment i').forEach((el,i)=>el.classList.toggle('lit',i<n));
}
function notice(msg=''){$('#note').hidden=!msg;$('#note').textContent=msg}
const uuid=n=>'6e40000'+n+'-b5a3-f393-e0a9-e50e24dcca9e';
function received(e){
 if(e.target!==tx)return;
 const v=e.target.value;
 for(let i=0;i<v.byteLength;i++)buffer+=String.fromCharCode(v.getUint8(i));
 const lines=buffer.split(/[\r\n]+/);buffer=lines.pop().slice(-80);
 for(const line of lines){
  if(action&&line===(action===192?'OK STANDBY':'OK RESET')){
   const msg=(action===192?'Standby bestätigt.':'Neustart bestätigt.')+' Zum Wecken das Pendel bewegen und neu verbinden.';
   reset();systemMessage=msg;systemView();notice(msg);return;
  }
  if(line.startsWith('H')||line.startsWith('@')){moduleLine(line);continue}
  const bat=line.match(/(\d+) mV (laedt|inaktiv|unbekannt)/);
  if(bat)battery(+bat[1],bat[2]);
  const power=line.match(/^C(\d+) L(\d+) R([01]) V(-?[01])$/);
  if(power&&reading){forecast(...power.slice(1).map(Number));reading=null}
  const cfg=line.match(/^N(\d+) T(\d+) H(\d+)(?: Z(\d+))?(?:( M)(R)?(P)?)?$/);
  if(cfg){settings=cfg.map(Number);audioSupported=!!cfg[5];circleSupported=!!cfg[6];systemSupported=!!cfg[7]}
  const m=line.match(/Modus (11|10|[1-9])\s+(\d+)%/);
  if(m){
   if(reading){clearTimes('Keine Lastdaten empfangen.');reading=null}
   if(settings){
    sleepSupported=settings[4]>=1&&settings[4]<=30;
    if(sleepSupported)sleepTimer.sync(settings[4]);
    supported=true;after.sync(settings[1]/5);speed.sync(settings[2]);actual=settings[3];settings=null;
   }else if(!supported)actual=Math.max(1,Math.min(8,Math.round(+m[2]*8/100)));
   mode=+m[1];last=Date.now();
   if(goal===actual)goal=null;
   level=goal??actual;render();notice();
   if(pending&&!waitingHistory)pending();
  }
 }
}
let attempt=0,deadline;
function reset(){
 systemSupported=false;action=0;systemMessage="";
 attempt++;clearTimeout(deadline);
 const old=device;device=null;online=false;opening=false;clearInterval(poll);
 if(tx)tx.removeEventListener('characteristicvaluechanged',received);
 if(old)old.removeEventListener('gattserverdisconnected',lost);
 if(pending)pending();rx=tx=null;actual=0;goal=requested=null;buffer='';
 settings=null;supported=sleepSupported=audioSupported=circleSupported=false;after.reset();speed.reset();sleepTimer.reset();mode=1;level=6;
 if(old?.gatt?.connected)old.gatt.disconnect();
 forgetHistory();battery(0);render();
}
function lost(){
 const uncertain=!!action;reset();
 if(uncertain){systemMessage='Verbindung beendet, Befehl nicht bestätigt. Zum Verbinden das Pendel bewegen.';systemView()}
 notice(systemMessage||'Verbindung getrennt. Pendel bewegen und neu verbinden.')}
async function pump(){
 if(!online||busy)return;
 busy=true;
 const current=rx;
 try{
  let first=true;
  while(online&&current===rx){
   if(action){
    const write=current.writeValueWithResponse||current.writeValue||current.writeValueWithoutResponse;
    await write.call(current,Uint8Array.of(action));
    if(current===rx&&action){
     await new Promise(resolve=>setTimeout(resolve,2000));
     if(current===rx&&action){action=0;systemMessage='Keine Bestätigung vom Pendel. Bitte Verbindung prüfen.';systemView()}
    }
    break;
   }
   let cmd='B';
   if(requested){cmd=requested===11?'R':String(requested%10);requested=null}
   else if(after.target!==null)cmd=String.fromCharCode(after.base+after.target-1);
   else if(speed.target!==null)cmd=String.fromCharCode(speed.base+speed.target-1);
   else if(sleepSupported&&sleepTimer.target!==null)cmd=String.fromCharCode(sleepTimer.base+sleepTimer.target-1);
   else if(actual&&goal!==null&&actual!==goal)cmd=goal>actual?'+':'-';
   else if(actual&&$('#attached').checked&&Date.now()>=nextRead)cmd=fullRead?'D':'H';
   else if(!first)break;
   first=false;
   waitingHistory=cmd==='H'||cmd==='D';
   if(waitingHistory){
    nextRead=Date.now()+minute;transfer=null;
    $('#trendNote').textContent='Modulspeicher wird gelesen …';
   }
   const ack=new Promise(resolve=>{const timer=setTimeout(()=>{pending=null;resolve(false)},cmd==='D'?32000:waitingHistory?5500:1700);
    pending=(ok=true)=>{clearTimeout(timer);pending=null;resolve(ok)}});
   const write=current.writeValueWithResponse||current.writeValue||current.writeValueWithoutResponse;
   await write.call(current,Uint8Array.of(cmd.charCodeAt(0)));
   const ok=await ack;
   waitingHistory=false;
   if(!ok&&(cmd==='H'||cmd==='D')&&current===rx){
    forgetHistory();nextRead=Date.now()+15000;
    $('#trendNote').textContent='Abruf unvollständig. Neuer Versuch in 15 Sekunden.';
    continue;
   }
   if(!ok){
    if(current===rx){goal=after.target=speed.target=sleepTimer.target=settings=null;actual=0;battery(0);notice('Keine Statusantwort. Die App fragt das Pendel erneut ab.')}
    break;
   }
   await new Promise(r=>setTimeout(r,85));
  }
 }catch(e){if(current===rx)lost()}
 finally{busy=false;waitingHistory=false;if(online&&action)pump()}
}
connect.onclick=async()=>{
 if(opening){reset();notice('Suche abgebrochen. Falls die Geräteauswahl noch offen ist, bitte schliessen.');return}
 if(online){reset();notice();return}
 if(!navigator.bluetooth?.requestDevice){
  notice('Für Bluetooth auf dem iPhone diese Adresse in Bluefy öffnen. Am PC funktioniert Chrome oder Edge. Die Vorschau ist hier verfügbar.');
  $('details:last-of-type').open=true;return;
 }
 const ticket=++attempt;
 opening=true;render();
 notice('Wähle «Chaospendel» im Bluetooth-Fenster. Kein Fenster? Öffne die Adresse direkt in Bluefy auf dem iPhone oder in Edge am PC.');
 deadline=setTimeout(()=>{
  if(ticket!==attempt||!opening)return;
  const found=!!device;
  reset();
  notice(found?'Das Pendel antwortet nicht. Bluefruit Connect trennen und erneut verbinden.':'Keine Geräteauswahl. Öffne diese Seite direkt in Bluefy (iPhone) oder Edge (PC), bewege das Pendel und tippe auf Verbinden.');
  $('details:last-of-type').open=true;
 },30000);
 try{
  const selected=await navigator.bluetooth.requestDevice({filters:[{name:'Chaospendel'},{services:[uuid(1)]}],optionalServices:[uuid(1)]});
  if(ticket!==attempt)return;
  device=selected;
  $('#state').textContent='Verbindung läuft …';
  notice('Chaospendel ausgewählt. Bluetooth-Dienst wird geöffnet …');
  device.addEventListener('gattserverdisconnected',lost);
  const server=await device.gatt.connect();
  if(ticket!==attempt){if(device!==selected)server.disconnect();return}
  const service=await server.getPrimaryService(uuid(1));
  if(ticket!==attempt)return;
  const input=await service.getCharacteristic(uuid(2));
  if(ticket!==attempt)return;
  const output=await service.getCharacteristic(uuid(3));
  if(ticket!==attempt)return;
  rx=input;tx=output;
  tx.addEventListener('characteristicvaluechanged',received);
  await tx.startNotifications();
  if(ticket!==attempt)return;
  clearTimeout(deadline);notice();
  systemMessage="";opening=false;online=true;last=Date.now();render();pump();
  poll=setInterval(()=>{
   if(!waitingHistory&&batteryTime&&Date.now()-batteryTime>6500)battery(0);
   if(!device?.gatt.connected)lost();else if(!document.hidden&&Date.now()-last>3000)pump()
  },1000);
 }catch(err){
  if(ticket!==attempt)return;
  reset();notice(err.name==='SecurityError'||err.name==='NotAllowedError'?
   'Bluetooth-Zugriff blockiert. Öffne die Seite direkt in Bluefy oder Edge und prüfe die Bluetooth-Berechtigung.':
   'Keine Verbindung. Bluefruit Connect trennen, das Pendel bewegen und Chaospendel auswählen.');
 }
};
document.addEventListener('visibilitychange',()=>{if(!document.hidden&&online){if(!waitingHistory){fullRead=true;nextRead=0}battery(0);pump()}});
render();
const canvas=$('canvas'),ctx=canvas.getContext('2d'),pi=Math.PI;
let elapsed=0,frameTime=0;
function draw(ms){
 requestAnimationFrame(draw);
 if(document.hidden)return;
 elapsed+=Math.min(100,ms-frameTime)/1000*(mode<=2||mode>=9?1:speed.value/4);frameTime=ms;
 const t=elapsed,w=canvas.clientWidth,h=canvas.clientHeight,r=Math.min(h*.31,w*.22);
 if(!w||!h)return;
 if(canvas.width!==2*w||canvas.height!==2*h){canvas.width=w*2;canvas.height=h*2}
 ctx.setTransform(2,0,0,2,w,h);ctx.clearRect(-w/2,-h/2,w,h);
 function circle(x,y,a,c){ctx.fillStyle=c;ctx.beginPath();ctx.arc(x,y,a,0,pi*2);ctx.fill()}
 for(let k=0;k<60;k++){
  ctx.rotate(pi/30);ctx.fillStyle=k%5?'#273347':'#607591';ctx.fillRect(-.6,r*1.41,1.2,k%5?2:5)
 }
 for(let i=0;i<7;i++){
  const a=(i-1)*pi/3,x=i?r*Math.cos(a):0,y=i?r*Math.sin(a):0;
  const s=.52+.48*Math.sin(t*1.7);
  let hue=200,sat=0,v=1;
  if(mode===11){
   const angle=pi*Math.sin(t*0.85);
   hue=(angle*180/pi+360)%360;sat=100;
   if(i===0)circle(1.29*r*Math.cos(angle),1.29*r*Math.sin(angle),r*.055,'#fff');
  }else if(mode>=9){
   const beat=t*2.3%1;
   v=.06+(.62+.28*Math.sin(t*3.8))*Math.exp(-beat*3.9)+.12*Math.sin(t*12)**2;
   if(mode===10){hue=275*(1-v);sat=100}
  }
  if(mode===1)v=s;
  if(mode===2){hue=275*(1-s);sat=95}
  if(mode===3){const d=a-pi/2-2*Math.sin(t*2);v=i?Math.max(0,1-Math.abs(Math.atan2(Math.sin(d),Math.cos(d)))/1.1):0}
  if(mode===4||mode===5){v=.53-.47*Math.cos(t*2*pi/5);if(mode===5){sat=98;hue=t*24}}
  if(mode===6){const d=((t*4-i+1)%6+6)%6;v=i?Math.max(Math.exp(-d*.87),d-5):0;hue=t*30;sat=100-45*v}
  if(mode===7){const f=Math.sin((i?a:t*.26)-t*.85+.65*Math.sin(2*a+t));hue=206+69*f;sat=86;v=.65+.35*f}
  if(mode===8){const d=i?Math.sin(a-1.3*Math.sin(2*t)):.1*Math.sin(3*t);hue=165+56*Math.abs(d);sat=65+30*Math.abs(d);v=Math.max(0,Math.min(1,.6+d*1.7))}
  circle(x,y,r*.20,'#212d40');
  if(i&&(!online||systemSupported)&&(mode<=2||mode===4||mode===5||mode>=9))continue;
  ctx.globalAlpha=v*Math.sqrt(level/8);
  const glow=ctx.createRadialGradient(x,y,0,x,y,r*.82);
  const color='hsl('+hue+' '+sat+'% ';
  glow.addColorStop(0,color+'64% / .85)');glow.addColorStop(1,color+'55% / 0)');
  circle(x,y,r*.82,glow);circle(x,y,r*.20,color+'65%)');circle(x,y,r*.13,color+'81%)');ctx.globalAlpha=1
 }
}
requestAnimationFrame(draw);

// Nur ein vom aktiven Worker beantworteter Lesetest bestaetigt die lokale Kopie.
async function offlineCheck(){
 const button=$('#verify'),panel=$('#offline'),status=$('#offlineState'),info=$('#offlineInfo');
 if(button.disabled)return;
 button.disabled=true;
 const ble=!!navigator.bluetooth?.requestDevice;
 $('#bleInfo').textContent=ble?'Web Bluetooth vorhanden. Die Verbindung prüfst du mit «Verbinden».':'Web Bluetooth fehlt. Öffne diese Adresse auf dem iPhone in Bluefy.';
 panel.dataset.ready='no';
 status.textContent='Offline-Speicher wird geprüft …';
 info.textContent='';
 let deadline;
 try{
  if(!window.isSecureContext || !navigator.serviceWorker || !window.caches || location.protocol==='file:'){
   status.textContent='Offline-Start nicht verfügbar';
   info.textContent='Dieser Browser erlaubt hier keinen Offline-Speicher. Lass den geladenen Tab offen, wenn du die Internetverbindung trennst.';
   return;
  }
  const sw=navigator.serviceWorker;
  const test=async()=>{
   if(!sw.controller){
    await sw.register('./sw.js',{scope:'./',updateViaCache:'none'});
    await sw.ready;
    if(!sw.controller)await new Promise(resolve=>sw.addEventListener('controllerchange',resolve,{once:true}));
   }
   if(!sw.controller)throw Error('inactive');
   const result=await fetch('./__pendel_offline_test',{cache:'no-store'});
   if(!result.ok || await result.text()!=='pendel-offline-12')throw Error('cache');
  };
  await Promise.race([test(),new Promise((_,reject)=>{deadline=setTimeout(()=>reject(Error('timeout')),12000)})]);
  panel.dataset.ready='yes';
  status.textContent=navigator.onLine?'Offline-Kopie bereit':'Offline · Kopie bereit';
  info.textContent='Steuerung und Animation wurden aus dem Speicher dieses Browsers gelesen. Der Test benötigt keine Verbindung zum Pendel.';
 }catch(e){
  status.textContent='Offline-Kopie nicht bestätigt';
  info.textContent='Bitte die Seite mit Internet neu laden und erneut prüfen. Falls der Hinweis bleibt, lass den Tab offen. Prüfhinweis: '+(e.name==='Error'?e.message:e.name);
 }finally{
  clearTimeout(deadline);button.disabled=false;
 }
}
$('#verify').onclick=offlineCheck;
window.addEventListener('online',offlineCheck);
window.addEventListener('offline',offlineCheck);
offlineCheck();
const installButton = $('#installApp');
window.addEventListener('beforeinstallprompt', event => {
  event.preventDefault();
  installButton.hidden = false;
  installButton.onclick = async () => {
    installButton.hidden = true;
    await event.prompt();
  };
});
window.addEventListener('appinstalled', () => installButton.hidden = true);
if (matchMedia('(display-mode: standalone)').matches) $('#setup').hidden = true;
$('#copyLink').onclick = async function () {
  const url = new URL('./', location.href).href;
  try {
    await navigator.clipboard.writeText(url);
    this.textContent = 'Adresse kopiert';
  } catch {
    window.prompt('Adresse kopieren', url);
  }
};
