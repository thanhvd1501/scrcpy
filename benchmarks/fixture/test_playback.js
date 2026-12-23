// Browser controller unit fixture. Run: node benchmarks/fixture/test_playback.js
const assert = require("node:assert/strict");
const fs = require("node:fs");
const vm = require("node:vm");
const path = require("node:path");
const inline = fs.readFileSync(path.join(__dirname, "playback.html"), "utf8")
  .match(/<script>([\s\S]*?)<\/script>/)[1];

function element() {
  const listeners = new Map();
  const classes = new Set();
  return {
    hidden:false, currentTime:0,
    classList: {
      add(name) { classes.add(name); },
      remove(name) { classes.delete(name); },
      contains(name) { return classes.has(name); },
    },
    addEventListener(name, callback) { listeners.set(name, callback); },
    emit(name) { listeners.get(name)?.(); },
  };
}
async function main() {
  const video = element(), status = element(), message = element(), start = element();
  const document = element(), window = element();
  const events = [], timers = new Map();
  let timerID = 0;
  let callback, commandRequests = 0, next = {action:"play", run:1};
  Object.assign(video, {
    duration:150, videoWidth:1280, videoHeight:720,
    pause() {}, play:async () => {},
    requestVideoFrameCallback(fn) { callback = fn; return 1; },
    cancelVideoFrameCallback() { callback = null; },
  });
  Object.defineProperty(video, "src", {set() { queueMicrotask(() => video.emit("canplay")); }});
  document.getElementById = name => ({video,status,message,start})[name];
  vm.runInNewContext(inline, {
    document, window, URL:{createObjectURL:()=> "blob:test"},
    performance:{now:()=>1000},
    setTimeout(fn, delay) { timers.set(++timerID, {fn,delay}); return timerID; },
    clearTimeout(id) { timers.delete(id); },
    async fetch(url, options) {
      if (url === "clip") return {ok:true, blob:async() => ({size:123})};
      if (url === "event") {
        events.push(JSON.parse(options.body));
        return {ok:true};
      }
      if (url === "command") {
        commandRequests++;
        return {ok:true, json:async() => next};
      }
      throw Error("unexpected fetch " + url);
    }
  });
  async function fireTimer(delay) {
    const item = [...timers].find(([, timer]) => timer.delay === delay);
    assert.ok(item, "timer missing: " + delay);
    timers.delete(item[0]);
    await item[1].fn();
  }
  const flush = () => new Promise(resolve => setImmediate(resolve));
  await flush();
  assert.equal(events[0].kind, "ready");
  assert.equal(events[0].run, 0);
  await fireTimer(500); // first command
  await flush();
  assert.equal(commandRequests, 1);
  assert.equal(video.currentTime, 0, "ordinary benchmark starts at zero");
  for (const pos of [0.01, 5.01, 30.01, 120, 140.01, 145.01]) {
    video.currentTime = pos;
    callback(1000, {mediaTime:pos});
    assert.equal(status.classList.contains("postroll"), false,
                 "no postroll motion during warmup, active, or static segment");
  }
  assert.equal(commandRequests, 1, "no polling during active playback");
  video.currentTime = 150;
  video.emit("ended");
  await flush();
  assert.equal(status.classList.contains("postroll"), true);
  assert.deepEqual(events.filter(e=>["start","active","static","end"].includes(e.kind))
    .map(e=>[e.kind,e.run,e.pos]), [["start",1,0.01],["active",1,30.01],
                                  ["static",1,140.01],["end",1,150]]);
  assert.equal(events.filter(e=>e.kind==="sample").length, 5);
  await fireTimer(500); // unchanged command must not replay
  assert.equal(callback, null);
  await fireTimer(4000);
  assert.equal(status.classList.contains("postroll"), false,
               "postroll animation stops by itself");
  next = {action:"play", run:2};
  await fireTimer(500);
  callback(1000, {mediaTime:0.02});
  for (const pos of [30.01, 140.01]) {
    video.currentTime = pos;
    callback(1000, {mediaTime:pos});
  }
  video.currentTime = 150;
  video.emit("ended");
  await flush();
  assert.equal(status.classList.contains("postroll"), true);
  next = {action:"play", run:3};
  await fireTimer(500);
  assert.equal(status.classList.contains("postroll"), false,
               "new run cancels pending idle animation");
  assert.equal([...timers.values()].some(t => t.delay === 4000), false);
  callback(1000, {mediaTime:0.02});
  document.hidden = true;
  document.emit("visibilitychange");
  await flush();
  const last = events.at(-1);
  assert.equal(last.kind,"hidden");
  assert.equal(last.run,3);
  assert.equal(last.fatal,true);
  assert.equal(status.classList.contains("postroll"), false);
  document.hidden = false;
  next = {action:"play", run:4, teardown_smoke:true};
  await fireTimer(500);
  assert.equal(video.currentTime, 137, "explicit teardown smoke starts at 137s");
  for (const pos of [137.01, 140.01]) {
    video.currentTime = pos;
    callback(1000, {mediaTime:pos});
  }
  video.currentTime = 150;
  video.emit("ended");
  await flush();
  assert.deepEqual(events.filter(e => e.run === 4
      && ["start","active","static","end"].includes(e.kind))
    .map(e => [e.kind,e.pos]), [["start",137.01],["active",137.01],
                              ["static",140.01],["end",150]]);
  assert.equal(status.classList.contains("postroll"), true);
  next = {action:"play", run:5, teardown_smoke:true, quiet_after_end:true};
  await fireTimer(500);
  callback(1000, {mediaTime:137.01});
  callback(1000, {mediaTime:140.01});
  video.currentTime = 150;
  video.emit("ended");
  await flush();
  assert.equal(status.hidden, true);
  assert.equal(status.classList.contains("postroll"), false);
  assert.equal(events.at(-1).kind, "end");
  await fireTimer(1250);
  await flush();
  assert.equal(events.at(-1).kind, "settled");
  assert.equal(events.at(-1).run, 5);
  next = {action:"play", run:6, teardown_smoke:true, quiet_after_end:true};
  await fireTimer(500);
  callback(1000, {mediaTime:137.01});
  callback(1000, {mediaTime:140.01});
  video.currentTime = 150;
  video.emit("ended");
  document.hidden = true;
  document.emit("visibilitychange");
  await flush();
  assert.equal(events.at(-1).kind, "hidden");
  assert.equal([...timers.values()].some(t => t.delay === 1250), false);
  assert.equal(events.some(e => e.kind === "settled" && e.run === 6), false);
  next = {action:"stop", run:0};
  await fireTimer(500);
  assert.equal(status.classList.contains("postroll"), false,
               "stop command cancels postroll");
  assert.equal([...timers.values()].some(t => t.delay === 4000), false);
  assert.ok(events.every(e=>typeof e.t_ms==="number"));
  console.log("PASS: ready/run IDs/phase markers/samples/idle-only polling/hidden abort/postroll isolation and cleanup");
}
main().catch(error => { console.error(error); process.exitCode=1; });
