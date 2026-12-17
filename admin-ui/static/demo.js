// Demo mode: simulated controllers so the admin UI can be tried — and
// screenshotted — without hardware or mDNS. Loaded before the main script, it
// answers the page's /api/discover and /api/proxy/* calls in the browser,
// mirroring the firmware's /api/status, /api/config and /api/action responses.
// Used by the GitHub Pages demo and by the server's DEMO=1 mode.
(function(){
  const START = Date.now();
  const now = () => Math.floor(Date.now() / 1000);

  // name, hostname, moisture, threshold, overrides
  const PLANTS = [
    ['Monstera', 'monstera', 52, 30, {}],
    ['Fiddle Leaf Fig', 'fiddle', 65, 30, {}],
    ['Snake Plant', 'snake', 38, 30, {foodInterval: 0}],
    ['Pothos', 'pothos', 18, 30, {}],
    ['Peace Lily', 'lily', 0, 35, {sensorFault: 1, raw: 1023,
      sensorFaultReason: 'OPEN (raw=1023 ≥ 1018) — sensor disconnected or broken wire'}],
  ];

  const state = {};
  PLANTS.forEach(([name, host, moisture, threshold, extra], i) => {
    const s = {
      plantName: name, hostname: host,
      mac: 'A4:CF:12:00:00:' + (0x10 + i).toString(16).toUpperCase(),
      ip: '192.168.1.' + (50 + i), version: '6.1',
      moisture, raw: Math.round(600 - moisture * 3), sensorFault: 0, sensorFaultReason: '',
      threshold, targetTolerance: 10, ledBandWidth: 20,
      ledEnabled: 1, pumpEnabled: 1, pumpState: 0, pumpSafetyError: 0,
      wifiConnected: 1, wifiRssi: -48 - i * 5, wateringDuration: 3000,
      dryValue: 600, wetValue: 300,
      pumpActivations: 3 + i * 4, pumpActiveSeconds: (3 + i * 4) * 3,
      lastFoodDate: now() - 86400 * (4 + i * 6), foodInterval: 14,
    };
    state[s.ip] = Object.assign(s, extra);
  });

  // Same rules as getLedState() in the firmware.
  function ledState(s){
    if(!s.ledEnabled) return 0;
    if(s.pumpSafetyError || s.sensorFault) return 6;
    const greenLo = s.threshold + s.targetTolerance;
    const greenHi = s.threshold + s.ledBandWidth + s.targetTolerance;
    if(s.moisture >= greenLo && s.moisture <= greenHi) return 1;
    if(s.moisture > greenHi + s.targetTolerance) return 3;
    if(s.moisture > greenHi) return 2;
    if(s.moisture < s.threshold) return 5;
    return 4;
  }

  function status(s){
    return Object.assign({}, s, {
      rawMin: s.raw - 2, rawMax: s.raw + 3, rawSpread: 5,
      greenLo: s.threshold + s.targetTolerance,
      greenHi: s.threshold + s.ledBandWidth + s.targetTolerance,
      ledState: ledState(s),
      uptime: Math.floor((Date.now() - START) / 1000) + 3 * 86400,
    });
  }

  function action(s, name){
    switch(name){
      case 'triggerPump':
        if(s.pumpSafetyError) return [400, 'SAFETY ERROR'];
        if(!s.pumpEnabled) return [400, 'Pump disabled'];
        s.pumpActivations++;
        s.pumpActiveSeconds += Math.floor(s.wateringDuration / 1000);
        if(!s.sensorFault){
          s.moisture = Math.min(100, s.moisture + 15);
          s.raw = Math.round(600 - s.moisture * 3);
        }
        return [200, 'Pump triggered'];
      case 'togglePumpEnable':
        s.pumpEnabled = s.pumpEnabled ? 0 : 1;
        return [200, 'Pump ' + (s.pumpEnabled ? 'enabled' : 'disabled')];
      case 'toggleLedEnable':
        s.ledEnabled = s.ledEnabled ? 0 : 1;
        return [200, 'LED ' + (s.ledEnabled ? 'enabled' : 'disabled')];
      case 'testLeds': return [200, 'LED test complete'];
      case 'markFood': s.lastFoodDate = now(); return [200, 'Plant food recorded'];
    }
    return [400, 'Unknown action'];
  }

  const CONFIG_KEYS = {
    plantName: 'plantName', hostname: 'hostname', moistureThreshold: 'threshold',
    wateringDuration: 'wateringDuration', dryValue: 'dryValue', wetValue: 'wetValue',
    targetTolerance: 'targetTolerance', ledBandWidth: 'ledBandWidth',
    lastFoodDate: 'lastFoodDate', foodInterval: 'foodInterval',
  };

  function json(code, body){
    return new Response(JSON.stringify(body), {status: code, headers: {'Content-Type': 'application/json'}});
  }

  function handle(url, init){
    if(url.pathname.endsWith('/api/discover')){
      return json(200, Object.values(state).map(s => ({
        name: s.hostname + '._plantmon._tcp.local.', ip: s.ip, port: 80,
        host: 'http://' + s.ip + ':80',
        txt: {name: s.plantName, mac: s.mac, version: s.version},
        lastSeen: Date.now() / 1000,
      })));
    }
    const m = url.pathname.match(/\/api\/proxy\/(status|action|config)$/);
    if(!m) return null;
    const s = state[url.searchParams.get('ip')];
    if(!s) return json(502, {error: 'demo: no controller at ' + url.searchParams.get('ip')});
    let body = {};
    try { body = init && init.body ? JSON.parse(init.body) : {}; } catch(e) {}
    if(m[1] === 'status') return json(200, status(s));
    if(m[1] === 'action'){
      const [code, msg] = action(s, body.action || '');
      return json(code, {action: body.action || '', message: msg});
    }
    let updated = false;
    for(const key in CONFIG_KEYS){
      const v = body[key];
      if(v === undefined || v === null || v === '') continue;
      const field = CONFIG_KEYS[key];
      s[field] = typeof s[field] === 'string' ? String(v) : Number(v);
      updated = true;
    }
    return json(updated ? 200 : 400, {updated: updated ? 1 : 0, message: 'ok'});
  }

  const realFetch = window.fetch.bind(window);
  window.fetch = async (input, init) => {
    const url = new URL(typeof input === 'string' ? input : input.url, location.href);
    if(url.origin === location.origin){
      const resp = handle(url, init);
      if(resp) return resp;
    }
    return realFetch(input, init);
  };

  document.addEventListener('DOMContentLoaded', () => {
    const bar = document.createElement('div');
    bar.style.cssText = 'padding:8px 16px;margin:-20px -20px 16px;background:#1c2a3f;color:#cbd5e1;font-size:13px;text-align:center';
    bar.innerHTML = 'Live demo: five simulated controllers, no hardware. Changes reset on reload. · ' +
      '<a href="https://github.com/bnelford/plant-monitoring" style="color:#7cc4ff">Source on GitHub</a>';
    document.body.prepend(bar);
  });
})();
