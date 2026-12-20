// Developer-only browser loopback. No getUserMedia, signaling server or STUN/TURN server.
const { chromium } = require('playwright');
const path = require('node:path');
const meterSource = require('node:fs').readFileSync(path.join(__dirname, 'pcm-meter.js'), 'utf8');

async function run({kinds, meterSource}) {
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  function check(condition, reason) {
    if (!condition) throw new Error(kinds.join('+') + ': ' + reason);
  }
  async function until(condition, reason) {
    const deadline = performance.now() + 7000;
    while (!condition()) {
      check(performance.now() < deadline, reason);
      await sleep(30);
    }
  }

  const tx = new RTCPeerConnection({iceServers: [], bundlePolicy: 'max-bundle'});
  const rx = new RTCPeerConnection({iceServers: [], bundlePolicy: 'max-bundle'});
  const senders = {};
  let timer, audio, reader, videoFailure, playout;
  const pixels = [];
  const pcm = [];
  const report = {tracks: kinds};
  try {
    // In dual mode anchor BUNDLE on audio, the track that survives video stop.
    if (kinds.includes('audio')) {
      audio = new AudioContext({sampleRate: 48000, sinkId: {type: 'none'}});
      await audio.resume();
      const module = URL.createObjectURL(new Blob([meterSource], {type: 'text/javascript'}));
      try {
        await audio.audioWorklet.addModule(module);
      } finally {
        URL.revokeObjectURL(module);
      }
      const tone = audio.createOscillator();
      tone.frequency.value = 440;
      const volume = audio.createGain();
      volume.gain.value = 0.25;
      const target = audio.createMediaStreamDestination();
      tone.connect(volume).connect(target);
      tone.start();
      senders.audio = tx.addTrack(target.stream.getAudioTracks()[0]);
    }
    if (kinds.includes('video')) {
      const source = document.createElement('canvas');
      source.width = 1280;
      source.height = 720;
      const pen = source.getContext('2d');
      let tick = 0;
      function draw() {
        pen.fillStyle = tick++ % 12 < 6 ? '#f00' : '#00f';
        pen.fillRect(0, 0, source.width, source.height);
        // Keep the stream active between colour changes.
        pen.fillStyle = '#fff';
        pen.fillRect(tick * 17 % 1280, 0, 40, 40);
      }
      draw();
      timer = setInterval(draw, 1000 / 30);
      const track = source.captureStream(30).getVideoTracks()[0];
      track.contentHint = 'detail';
      senders.video = tx.addTrack(track);
      const params = senders.video.getParameters();
      params.degradationPreference = 'maintain-resolution';
      params.encodings[0].maxBitrate = 5000000;
      await senders.video.setParameters(params);
    }

    // Wait for final SDP including local host candidates; never print SDP or addresses.
    async function exchange(from, to) {
      await from.setLocalDescription();
      await until(() => from.iceGatheringState === 'complete', 'ICE gathering timeout');
      check(from.localDescription.sdp.includes('a=candidate:'), 'no local ICE candidates, check host networking policy');
      await to.setRemoteDescription(from.localDescription);
    }
    await exchange(tx, rx);
    await exchange(rx, tx);
    await until(() => rx.connectionState === 'connected', 'WebRTC connection timeout');
    const tracks = rx.getReceivers().map(receiver => receiver.track);
    check(tracks.map(t => t.kind).sort().join() === [...kinds].sort().join(), 'wrong remote tracks');

    async function readFrames(track) {
      const canvas = new OffscreenCanvas(1, 1);
      const context = canvas.getContext('2d', {willReadFrequently: true});
      reader = new MediaStreamTrackProcessor({track}).readable.getReader();
      for (;;) {
        const {value: frame, done} = await reader.read();
        if (done) return;
        try {
          const {displayWidth: width, displayHeight: height} = frame;
          context.drawImage(frame, width / 2, height / 2, 1, 1, 0, 0, 1, 1);
          const [r, g, b] = context.getImageData(0, 0, 1, 1).data;
          pixels.push({r, g, b, width, height});
        } finally {
          frame.close();
        }
      }
    }
    for (const track of tracks) {
      if (track.kind === 'video') {
        readFrames(track).catch(error => { videoFailure = error; });
      } else {
        // Chromium starts WebRTC's remote audio playout when a media element
        // consumes the track. Keep the element muted; only the worklet reads PCM.
        playout = document.createElement('audio');
        playout.muted = true;
        playout.srcObject = new MediaStream([track]);
        await playout.play();
        const meter = new AudioWorkletNode(audio, 'pcm-meter');
        meter.port.onmessage = ({data}) => pcm.push(data);
        audio.createMediaStreamSource(playout.srcObject).connect(meter);
        meter.connect(audio.destination);
      }
    }
    function audioStats() {
      let frames = 0, crossings = 0, energy = 0;
      for (const block of pcm) {
        frames += block.frames;
        crossings += block.crossings;
        energy += block.energy;
      }
      return {
        sampleRate: audio.sampleRate, frames,
        rms: +Math.sqrt(energy / frames).toFixed(5),
        hz: Math.round(crossings * audio.sampleRate / frames)
      };
    }
    function checkTone(ms) {
      const stats = audioStats();
      check(stats.frames >= 0.75 * audio.sampleRate * ms / 1000 &&
        stats.rms > 0.04 && Math.abs(stats.hz - 440) < 20, 'invalid PCM ' + JSON.stringify(stats));
      return stats;
    }
    function checkPattern() {
      if (videoFailure) throw videoFailure;
      const smaller = pixels.find(f => f.width !== 1280 || f.height !== 720);
      if (smaller) throw new Error('unexpected resolution ' + smaller.width + 'x' + smaller.height);
      check(pixels.some(({r,b}) => r > 180 && b < 70) &&
        pixels.some(({r,b}) => b > 180 && r < 70), 'missing red/blue pattern');
    }
    function packetCounts(stats) {
      return Object.fromEntries([...stats.values()].filter(s => s.type === 'inbound-rtp')
        .map(s => [s.kind, s.packetsReceived]));
    }

    if (reader) {
      await until(() => videoFailure || pixels.some(f => f.width === 1280 && f.height === 720),
        'no 720p frame after setup');
      if (videoFailure) throw videoFailure;
    }
    await sleep(900); // Allow jitter buffers and the audio graph to settle.
    pixels.length = pcm.length = 0;
    const start = performance.now();
    await sleep(2500);
    const elapsed = performance.now() - start;
    if (audio) report.audio = checkTone(elapsed);
    if (reader) {
      checkPattern();
      report.video = {width: 1280, height: 720, frames: pixels.length,
        fps: +(pixels.length * 1000 / elapsed).toFixed(1)};
      check(report.video.fps >= 24, 'insufficient FPS ' + report.video.fps);
    }
    const stats = await rx.getStats();
    report.receivedPackets = packetCounts(stats);
    check(kinds.every(k => report.receivedPackets[k] > 0), 'missing incoming RTP');
    const transport = [...stats.values()].find(s => s.type === 'transport' && s.selectedCandidatePairId);
    const pair = stats.get(transport.selectedCandidatePairId);
    check([pair.localCandidateId, pair.remoteCandidateId].every(id =>
      stats.get(id).candidateType === 'host'), 'expected host candidates');

    if (audio) {
      senders.audio.track.enabled = false;
      await sleep(500);
      pixels.length = pcm.length = 0;
      await sleep(800);
      const muted = audioStats();
      check(muted.frames >= 24000 && muted.rms < 0.01, 'mute failed ' + JSON.stringify(muted));
      report.mutedRms = muted.rms;
      if (reader) checkPattern(); // Audio can be muted independently.
      senders.audio.track.enabled = true;
      await sleep(400);
      pcm.length = 0;
      await sleep(700);
      report.resumedHz = checkTone(700).hz;
    }
    // Stop and negotiate each transceiver. RTP padding after replaceTrack(null)
    // alone is legal, so assert remote track termination and absence of content.
    report.stopped = [];
    for (const kind of kinds) {
      const remote = tracks.find(track => track.kind === kind);
      const source = senders[kind].track;
      source.stop();
      tx.getTransceivers().find(t => t.sender === senders[kind]).stop();
      await tx.setLocalDescription();
      await rx.setRemoteDescription(tx.localDescription);
      await rx.setLocalDescription();
      await tx.setRemoteDescription(rx.localDescription);
      await until(() => remote.readyState === 'ended', 'remote ' + kind + ' did not end');
      check(source.readyState === 'ended', 'source still active');
      await sleep(450);
      pixels.length = pcm.length = 0;
      await sleep(650);
      if (kind === 'video') {
        check(!pixels.length, 'video frames after stopping');
        if (audio) checkTone(650); // Audio survives video stop.
      } else {
        check(pcm.every(b => b.energy / b.frames < 0.0001), 'sound after stopping');
      }
      report.stopped.push(kind);
    }
    if (videoFailure) throw videoFailure;
    return report;
  } finally {
    clearInterval(timer);
    if (playout) playout.srcObject = null;
    for (const sender of tx.getSenders()) sender.track?.stop();
    await reader?.cancel();
    tx.close();
    rx.close();
    await audio?.close();
  }
}

async function main() {
  const browser = await chromium.launch({executablePath: process.env.CHROMIUM_PATH});
  try {
    console.log(JSON.stringify({chromium: browser.version(), source: 'synthetic'}));
    for (const kinds of [['video'], ['audio'], ['video', 'audio']]) {
      const page = await browser.newPage();
      // Local secure context for AudioWorklet. Fulfill in memory without a web server.
      await page.route('**/*', route => {
        switch (route.request().url()) {
          case 'http://localhost/':
            return route.fulfill({contentType: 'text/html', body: '<button>Run</button>',
              headers: {'Permissions-Policy': 'camera=(), microphone=()'}});
          default:
            return route.abort();
        }
      });
      await page.goto('http://localhost/');
      await page.click('button');
      let timeout;
      try {
        const result = await Promise.race([
          page.evaluate(run, {kinds, meterSource}),
          new Promise((_, reject) => {
            timeout = setTimeout(() => reject(new Error('Probe timeout')), 35000);
          })
        ]);
        console.log(JSON.stringify(result));
      } catch (error) {
        console.error(error.message);
        process.exitCode = 1;
      } finally {
        clearTimeout(timeout);
        await page.close();
      }
    }
  } finally {
    await browser.close();
  }
}

main().catch(error => {
  console.error(error.message);
  process.exitCode = 1;
});
