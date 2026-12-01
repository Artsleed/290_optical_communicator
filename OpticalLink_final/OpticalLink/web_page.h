// web_page.h : the phone page, served from the Uno's own WiFi hotspot.
// The browser does the heavy lifting: it shrinks the photo to a 48x40 black &
// white bitmap and sends the finished bytes, so the Uno never sees a JPEG.
#pragma once

template <class C> static void sendPage(C &c) {
  c.print(F("HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n\r\n"));
  c.print(F(R"x(<!DOCTYPE html><meta name=viewport content='width=device-width,initial-scale=1'><title>OpticalLink</title>
<body style='font-family:sans-serif;max-width:440px;margin:auto;padding:12px'><h2>OpticalLink</h2>
<textarea id=t rows=4 maxlength=250 style='width:100%' placeholder='Message'></textarea>
<button onclick=st()>Send text</button><hr><input type=file id=f accept='image/*'>
<canvas id=c width=48 height=40 style='width:240px;image-rendering:pixelated;border:1px solid #888;display:block;margin:8px 0'></canvas>
<button onclick=si()>Send image</button> <b id=m></b>
)x"));
  c.print(F(R"x(<script>
var W=48,H=40,R=6,b=null,n=0,m=document.getElementById('m');
function g(i){return document.getElementById(i)}
function w(){fetch('/s').then(function(r){return r.text()}).then(function(x){m.textContent=x;if(!/^(confirm sent|failed)/.test(x)&&n++<90)setTimeout(w,1000)})}
function p(d,u){m.textContent='sending...';fetch(u,{method:'POST',body:d}).then(function(r){return r.text().then(function(x){m.textContent=x;if(r.ok){n=0;setTimeout(w,1000)}})}).catch(function(){m.textContent='no connection'})}
function st(){var v=g('t').value;if(v)p(v,'/t')}
function si(){if(b)p(b,'/i');else m.textContent='pick a photo first'}
)x"));
  c.print(F(R"x(g('f').onchange=function(e){var i=new Image();i.onload=function(){
var c=g('c').getContext('2d'),s=Math.min(W/i.width,H/i.height),a=i.width*s,h=i.height*s,k,l=[],t=0,d,o;
c.fillStyle='#000';c.fillRect(0,0,W,H);c.drawImage(i,(W-a)/2,(H-h)/2,a,h);d=c.getImageData(0,0,W,H);
for(k=0;k<W*H;k++){l[k]=d.data[4*k]*.3+d.data[4*k+1]*.59+d.data[4*k+2]*.11;t+=l[k]}t/=W*H;
b=new Uint8Array(3+R*H);b[0]=2;b[1]=W;b[2]=H;
for(k=0;k<W*H;k++){o=l[k]>t;if(o)b[3+((k/W|0)*R)+((k%W)>>3)]|=128>>(k%W&7);d.data[4*k]=d.data[4*k+1]=d.data[4*k+2]=o?255:0}
c.putImageData(d,0,0)};i.src=URL.createObjectURL(e.target.files[0])};
</script>
)x"));
}
