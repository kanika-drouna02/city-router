// Node is needed only for this optional development test, not for the viewer.
'use strict';
const fs=require('fs'),vm=require('vm'),assert=require('assert');
const path=require('path');
const html=fs.readFileSync(path.join(__dirname,'../tools/map_viewer.html'),'utf8');
const script=html.match(/<script id="viewer-code">([\s\S]*?)<\/script>/)[1];
const context={module:{exports:{}}};vm.runInNewContext(script,context);
const math=context.module.exports;
const same=(a,b)=>assert.ok(Math.abs(a-b)<1e-9,`${a} differs from ${b}`);
// A tall route must fit a wide viewport without distortion or clipping.
let view=math.fit({x:10,y:20,w:100,h:800},1000,500);
same(view.w/view.h,2);assert.ok(view.x<=10&&view.y<=20&&view.x+view.w>=110&&view.y+view.h>=820);
// Wheel zoom preserves the world point underneath an off-center cursor.
view={x:12,y:-6,w:900,h:450};let anchor=math.world(view,.13,.78);
let next=math.zoom(view,.2,.13,.78,1,3600),after=math.world(next,.13,.78);
same(anchor.x,after.x);same(anchor.y,after.y);same(next.w/next.h,2);
// Clamp extreme input to 512x, never to zero or an infinite viewBox.
next=math.zoom(view,1e-100,.5,.5,900/512,3600);same(next.w,900/512);
next=math.zoom(view,1e100,.5,.5,900/512,3600);same(next.w,3600);
// Dragging right/down moves the map right/down, with viewport-scaled travel.
next=math.pan(view,100,50,1000,500);same(next.x,-78);same(next.y,-51);
// Fit for a one-node route remains finite; extrema retain all route geometry.
const box=math.bounds([[8,4],[-2,10],[3,-1]]);same(box.x,-2);same(box.y,-1);same(box.w,10);same(box.h,11);
view=math.fit(math.bounds([[5,5]]),800,600);assert.ok(Number.isFinite(view.w)&&view.w>0);
console.log('PASS: fit/aspect ratio, cursor-anchored zoom, 512x clamps, drag scale, point bounds and singleton route.');
