/* =====================================================
   FLUX 'N' FURIOUS
   DASHBOARD SCRIPT
===================================================== */

const API = 'api.php';
const LOG_PAGE_SIZE = 20;     // rows per page in the data log
const SAMPLE_INTERVAL_SEC = 180;                       // must match SAMPLE_INTERVAL in the Arduino sketch
const LIVE_STALE_SEC = SAMPLE_INTERVAL_SEC + 60;       // live data older than this is "no data"
const ONLINE_SEC = 15;        // ESP-01S counts as offline after this many seconds of silence

/*
   Limits used for the colours, recommendations and gauges.
   "danger" must match the limits in the Arduino sketch (the buzzer sounds at "danger").
   "warn" = early warning, "low" = below the comfortable range.
*/
const LIMITS = {
    pm1:  { name: 'PM1.0',       warn: 25,   danger: 35,   unit: 'µg/m³' },
    pm25: { name: 'PM2.5',       warn: 35,   danger: 55,   unit: 'µg/m³' },
    pm10: { name: 'PM10',        warn: 100,  danger: 150,  unit: 'µg/m³' },
    eco2: { name: 'eCO2',        warn: 1000, danger: 2000, unit: 'ppm' },
    tvoc: { name: 'TVOC',        warn: 660,  danger: 2200, unit: 'ppb' },
    temp: { name: 'Temperature', warn: 30,   danger: 35,   low: 18, unit: '°C' },
    hum:  { name: 'Humidity',    warn: 70,   danger: 85,   low: 30, unit: '%' }
};

const ADVICE = {
    pm1:  { warn: 'Fine particles are rising. Improve ventilation.',
            danger: 'Fine particle level is dangerous. Stop the source, ventilate and wear a mask.' },
    pm25: { warn: 'PM2.5 is above the comfortable range. Turn on extraction or open a window.',
            danger: 'PM2.5 is dangerous. Pause soldering, ventilate and wear a mask.' },
    pm10: { warn: 'Dust level is rising. Ventilate and clean the work area.',
            danger: 'Dust level is dangerous. Stop work, ventilate and wear a mask.' },
    eco2: { warn: 'CO2 is building up. Open a door or window.',
            danger: 'Ventilation is poor. Ventilate the room now.' },
    tvoc: { warn: 'Solder fumes or VOCs detected. Use fume extraction and ventilate.',
            danger: 'High fume level. Stop soldering, ventilate and step away until it clears.' },
    temp: { warn: 'The workstation is getting warm. Take a break and ventilate.',
            danger: 'Temperature is too high. Stop work and cool the area down.',
            low: 'Temperature is low. Check the workspace heating.' },
    hum:  { warn: 'Humidity is high. Watch for condensation on boards and tools.',
            danger: 'Humidity is too high. Ventilate or dehumidify.',
            low: 'The air is very dry. Static discharge can damage electronics.' }
};

const COLORS = { ok: '#00d890', warn: '#ffb020', danger: '#ff4d4f', low: '#4da3ff', na: '#24385f' };
const RANK = { ok: 1, low: 2, warn: 3, danger: 4 };
const ICON = {
    ok: 'fa-check-circle', warn: 'fa-triangle-exclamation', danger: 'fa-circle-exclamation',
    low: 'fa-arrow-down', na: 'fa-circle-question'
};
const BADGE = { ok: 'NORMAL', warn: 'WARNING', danger: 'DANGER', low: 'LOW' };
const ALARM_BITS = [[1, 'PM1.0'], [2, 'PM2.5'], [4, 'PM10'], [8, 'eCO2'], [16, 'TVOC'], [32, 'Temperature'], [64, 'Humidity']];

const $ = id => document.getElementById(id);
const setText = (id, t) => { $(id).textContent = t; };
const num = v => (v === null || v === undefined || v === '') ? null : parseFloat(v);
const fmt = (v, d = 1) => (v === null ? '--' : v.toFixed(d));
const fmtDT = s => (s ? String(s).replace('T', ' ') : '--');

function fmtDur(sec) {
    sec = Math.max(0, Math.round(sec));
    const h = Math.floor(sec / 3600), m = Math.floor((sec % 3600) / 60), s = sec % 60;
    if (h) return `${h} h ${m} min`;
    if (m) return `${m} min ${s} s`;
    return `${s} s`;
}

// Session ended or not logged in: go to the login page
function authCheck(r) {
    if (r.status === 401) { location.href = 'login.php'; throw new Error('login required'); }
}

async function get(p) {
    const r = await fetch(API + '?' + new URLSearchParams(p));
    authCheck(r);
    if (!r.ok) throw new Error('HTTP ' + r.status);
    return r.json();
}

async function post(p) {
    const r = await fetch(API, { method: 'POST', body: new URLSearchParams(p) });
    authCheck(r);
    if (!r.ok) throw new Error('HTTP ' + r.status);
    return r.json();
}


/* =====================================================
   CLOCK
===================================================== */

function updateClock() {
    const now = new Date();
    $('time').textContent = now.toLocaleTimeString();
    $('date').textContent = now.toLocaleDateString('en-US', {
        weekday: 'short', month: 'short', day: 'numeric', year: 'numeric'
    });
}

setInterval(updateClock, 1000);
updateClock();


/* =====================================================
   STATUS (refreshed every 2 seconds)
===================================================== */

let S = null;          // last status from api.php
let page = 'dashboard';

function readVals(o) {
    return {
        pm1: num(o.pm1), pm25: num(o.pm25), pm10: num(o.pm10),
        eco2: num(o.eco2), tvoc: num(o.tvoc), temp: num(o.temperature), hum: num(o.humidity)
    };
}

function level(key, v) {
    if (v === null) return 'na';
    const L = LIMITS[key];
    if (v >= L.danger) return 'danger';
    if (v >= L.warn) return 'warn';
    if (L.low !== undefined && v < L.low) return 'low';
    return 'ok';
}

// Worst level of a group of sensors ('low' counts as normal for the headline)
function worst(keys, lv) {
    let w = null;
    keys.forEach(k => {
        if (lv[k] === 'na') return;
        const l = lv[k] === 'low' ? 'ok' : lv[k];
        if (w === null || RANK[l] > RANK[w]) w = l;
    });
    return w === null ? 'na' : w;
}

async function refresh() {
    try {
        const d = await get({ action: 'status' });
        const st = d.status;
        S = {
            desired: st.desired_mode,
            state: st.device_state,
            changedAt: st.state_changed_at,
            seenAgo: num(st.seen_ago),
            buzOn: Number(st.buzzer_on) === 1,
            buzCmd: Number(st.buzzer_cmd),
            pwrOn: Number(st.pwr_on),
            pwrCmd: Number(st.pwr_cmd),
            alarm: Number(st.alarm_mask),
            liveAge: num(d.live.age),
            vals: readVals(d.live),
            check: readVals(d.check),
            checkSeq: Number(d.check.seq),
            checkAt: { P: d.check.pms_at, G: d.check.sgp_at, D: d.check.dht_at }
        };
        S.online = S.seenAgo !== null && S.seenAgo <= ONLINE_SEC;
        render();
    } catch (e) {
        S = null;
        renderOffline();
    }
    if (page === 'sleep') loadSleepLog();
    if (page === 'autolog') loadAutoLog();
}

function render() {
    renderMode();
    renderDashboard();
    renderMaint();
    renderSleep();
}

function renderOffline() {
    $('sideStatus').className = 'system-status off';
    $('sideDot').className = 'status-dot off';
    setText('sideText', 'Server not reachable');
    $('modeInfo').textContent = 'Cannot reach api.php. Check that Apache and MySQL are running.';
}


/* =====================================================
   MODE SWITCH + SIDEBAR STATUS
===================================================== */

function renderMode() {
    const pending = S.desired !== S.state;

    document.querySelectorAll('#modeSwitch button').forEach(b => {
        b.classList.toggle('active', b.dataset.mode === S.state);
        b.classList.toggle('pending', pending && b.dataset.mode === S.desired);
    });

    const where = { AUTO: 'in AUTO mode', MAINTENANCE: 'in MAINTENANCE mode', SLEEP: 'asleep' };
    let info;
    if (!S.online) info = '<strong>ESP-01S offline.</strong> Commands run when it reconnects.';
    else if (pending) info = `Switching to <strong>${S.desired}</strong>...`;
    else info = `Device is <strong>${where[S.state]}</strong> since ${fmtDT(S.changedAt)}`;
    $('modeInfo').innerHTML = info;

    let cls = 'system-status', dot = 'status-dot', text = 'System Active';
    if (!S.online) { cls += ' off'; dot += ' off'; text = 'Device offline'; }
    else if (S.state === 'SLEEP') { cls += ' warn'; dot += ' warn'; text = 'Sleeping'; }
    else if (S.state === 'MAINTENANCE') { cls += ' warn'; dot += ' warn'; text = 'Maintenance mode'; }
    $('sideStatus').className = cls;
    $('sideDot').className = dot;
    setText('sideText', text);
}


/* =====================================================
   DASHBOARD
===================================================== */

function gauge(id, v, key, lvl) {
    const pct = (v === null || lvl === 'na') ? 0 : Math.max(0, Math.min(100, v / LIMITS[key].danger * 100));
    const deg = pct * 3.6, col = COLORS[lvl];
    $(id).style.background =
        `conic-gradient(${col} 0deg, ${col} ${deg}deg, var(--gauge-track) ${deg}deg, var(--gauge-track) 360deg)`;
}

function setCard(prefix, lvl, staleLabel, subject) {
    const badge = $(prefix + 'Status');
    badge.textContent = lvl === 'na' ? staleLabel : BADGE[lvl];
    badge.className = 'sensor-status ' + lvl;

    const text = { ok: 'normal', warn: 'above the comfortable range', danger: 'at danger level', low: 'below the comfortable range' };
    const foot = $(prefix + 'Footer');
    foot.className = 'sensor-footer ' + lvl;
    foot.innerHTML = `<i class="fas ${ICON[lvl]}"></i> ` +
        (lvl === 'na' ? staleLabel.charAt(0) + staleLabel.slice(1).toLowerCase() : `${subject} ${text[lvl]}`);
}

function renderDashboard() {
    const v = S.vals;
    const hasData = Object.values(v).some(x => x !== null);
    const stale = !hasData || !S.online || S.state !== 'AUTO' || S.liveAge === null || S.liveAge > LIVE_STALE_SEC;

    let staleLabel = 'NO DATA';
    if (!S.online) staleLabel = 'OFFLINE';
    else if (S.state === 'SLEEP') staleLabel = 'ASLEEP';
    else if (S.state === 'MAINTENANCE') staleLabel = 'PAUSED';

    // header line of the live section
    let liveInfo = 'Real-time workstation environmental conditions';
    if (!S.online) liveInfo = 'Device offline. Showing the last reading.';
    else if (S.state === 'SLEEP') liveInfo = 'The Arduino is asleep, so there is no live data. Showing the last reading.';
    else if (S.state === 'MAINTENANCE') liveInfo = 'Maintenance mode: live monitoring is paused. Showing the last reading.';
    else if (!hasData) liveInfo = 'Waiting for the first reading...';
    else if (!stale) {
        const next = SAMPLE_INTERVAL_SEC - S.liveAge;
        liveInfo = `Last reading ${fmtDur(S.liveAge)} ago. ` +
            (next > 0 ? `Next reading in about ${fmtDur(next)}.` : 'Taking a new reading...');
    }
    setText('liveInfo', liveInfo);

    $('sensorGrid').classList.toggle('stale', stale);

    setText('pm25', fmt(v.pm25, 1));
    setText('pm1', fmt(v.pm1, 1));
    setText('pm10', fmt(v.pm10, 1));
    setText('voc', fmt(v.tvoc, 0));
    setText('eco2', fmt(v.eco2, 0));
    setText('temperature', fmt(v.temp, 1));
    setText('humidity', fmt(v.hum, 0));

    const lv = {};
    Object.keys(LIMITS).forEach(k => { lv[k] = stale ? 'na' : level(k, v[k]); });

    gauge('pm25Gauge', v.pm25, 'pm25', lv.pm25);
    gauge('vocGauge', v.tvoc, 'tvoc', lv.tvoc);
    gauge('temperatureGauge', v.temp, 'temp', lv.temp);

    setCard('pm', worst(['pm1', 'pm25', 'pm10'], lv), staleLabel, 'Particulate level');
    setCard('voc', worst(['tvoc', 'eco2'], lv), staleLabel, 'Gas level');
    setCard('dht', worst(['temp', 'hum'], lv), staleLabel, 'Environment');

    renderAirQuality(worst(Object.keys(LIMITS), lv), staleLabel);
    renderBuzzer();
    renderSystem(stale, v);
    renderAlerts(lv, stale);
}

function renderAirQuality(w, staleLabel) {
    const titles = { ok: 'NORMAL', warn: 'WARNING', danger: 'DANGER', na: staleLabel };
    const texts = {
        ok: 'Air conditions are within the configured safe range.',
        warn: 'One or more readings are above the comfortable range.',
        danger: 'A dangerous level was detected. Follow the recommendations below.',
        na: 'No live data is available right now.'
    };
    const icons = { ok: 'fa-check', warn: 'fa-triangle-exclamation', danger: 'fa-xmark', na: 'fa-question' };
    $('aqCircle').className = 'quality-circle ' + (w === 'ok' ? '' : w);
    $('aqIcon').className = 'fas ' + icons[w];
    $('aqTitle').className = w === 'ok' ? '' : w;
    setText('aqTitle', titles[w]);
    setText('aqText', texts[w]);
}

function alarmNames(mask) {
    return ALARM_BITS.filter(b => mask & b[0]).map(b => b[1]).join(', ');
}

function renderBuzzer() {
    let title = 'STANDBY', text = 'Sounds when a reading reaches the danger level.', cls = '';

    if (!S.online) { title = 'UNKNOWN'; text = 'The device is offline.'; cls = 'off'; }
    else if (S.state === 'SLEEP') { title = 'OFF'; text = 'The Arduino is asleep, so the buzzer is off.'; cls = 'off'; }
    else if (S.state === 'MAINTENANCE') {
        title = S.buzOn ? 'MANUAL ON' : 'OFF';
        text = 'Maintenance mode: the buzzer follows the manual control.';
        cls = S.buzOn ? 'manual' : 'off';
    } else if (S.buzOn) {
        title = 'ALARM';
        text = 'Sounding for: ' + (alarmNames(S.alarm) || 'a dangerous reading') + '.';
        cls = 'alarm';
    }

    $('buzIcon').className = 'buzzer-icon ' + cls;
    $('buzIcon').closest('.overview-card').classList.toggle('buz-alarm', cls === 'alarm');
    $('buzTitle').className = cls;
    setText('buzTitle', title);
    setText('buzText', text);
}

function renderSystem(stale, v) {
    const set = (id, ok, okText) => {
        const el = $(id);
        if (stale) { el.textContent = '--'; el.className = 'off'; }
        else { el.textContent = ok ? okText : 'No data'; el.className = ok ? '' : 'bad'; }
    };
    set('stPms', v.pm1 !== null || v.pm25 !== null || v.pm10 !== null, 'Connected');
    set('stSgp', v.tvoc !== null || v.eco2 !== null, 'Connected');
    set('stDht', v.temp !== null || v.hum !== null, 'Connected');

    $('stEsp').textContent = S.online ? 'Online' : 'Offline';
    $('stEsp').className = S.online ? '' : 'bad';
}

function renderAlerts(lv, stale) {
    const items = [];

    if (!S.online) items.push(['danger', 'fa-plug-circle-xmark', 'The ESP-01S is offline. Check the WiFi and its power supply.']);
    else if (S.state === 'SLEEP') items.push(['info', 'fa-moon', 'The Arduino is asleep. Wake it from the Sleep page to resume monitoring.']);
    else if (S.state === 'MAINTENANCE') items.push(['info', 'fa-screwdriver-wrench', 'Maintenance mode: automatic monitoring and alarms are paused.']);
    else if (stale) items.push(['info', 'fa-hourglass-half', 'Waiting for new sensor data...']);
    else {
        Object.keys(LIMITS).forEach(k => {
            const l = lv[k];
            if (l === 'warn' || l === 'danger' || l === 'low') {
                const L = LIMITS[k];
                items.push([l, ICON[l], `<b>${L.name} ${fmt(S.vals[k], k === 'tvoc' || k === 'eco2' || k === 'hum' ? 0 : 1)} ${L.unit}.</b> ${ADVICE[k][l]}`]);
            }
        });
        if (!items.length) items.push(['ok', 'fa-check', 'All readings are within the safe range. No action needed.']);
    }

    $('alertList').innerHTML = items
        .map(i => `<div class="alert-item ${i[0]}"><i class="fas ${i[1]}"></i><span>${i[2]}</span></div>`)
        .join('');
}


/* =====================================================
   DATA LOG
===================================================== */

let logOffset = 0;

async function loadLog() {
    try {
        const d = await get({ action: 'log', limit: LOG_PAGE_SIZE, offset: logOffset });
        const total = Number(d.total);
        const keys = ['pm1', 'pm25', 'pm10', 'eco2', 'tvoc', 'temperature', 'humidity'];
        const map = { temperature: 'temp', humidity: 'hum' };
        const dec = { pm1: 1, pm25: 1, pm10: 1, eco2: 0, tvoc: 0, temperature: 1, humidity: 0 };

        $('logBody').innerHTML = d.rows.length ? d.rows.map(r => {
            const cells = keys.map(k => {
                const v = num(r[k]);
                return `<td class="${level(map[k] || k, v)}">${fmt(v, dec[k])}</td>`;
            }).join('');
            return `<tr><td>${fmtDT(r.t)}</td>${cells}</tr>`;
        }).join('') : '<tr><td class="empty" colspan="8">No readings saved yet.</td></tr>';

        const from = total ? logOffset + 1 : 0;
        const to = Math.min(logOffset + LOG_PAGE_SIZE, total);
        setText('logInfo', `${from}-${to} of ${total}`);
        $('logNewer').disabled = logOffset === 0;
        $('logOlder').disabled = logOffset + LOG_PAGE_SIZE >= total;
    } catch (e) {
        $('logBody').innerHTML = '<tr><td class="empty" colspan="8">Could not load the log.</td></tr>';
    }
}

$('logNewer').onclick = () => { logOffset = Math.max(0, logOffset - LOG_PAGE_SIZE); loadLog(); };
$('logOlder').onclick = () => { logOffset += LOG_PAGE_SIZE; loadLog(); };
setInterval(() => { if (page === 'log' && logOffset === 0) loadLog(); }, 30000);


/* =====================================================
   MAINTENANCE
===================================================== */

// One entry per sensor: P = PMS7003, G = SGP30, D = DHT22  (key, label, decimals)
const TESTS = {
    P: { keys: [['pm1', 'PM1.0', 1], ['pm25', 'PM2.5', 1], ['pm10', 'PM10', 1]] },
    G: { keys: [['eco2', 'eCO2', 0], ['tvoc', 'TVOC', 0]] },
    D: { keys: [['temp', 'Temperature', 1], ['hum', 'Humidity', 0]] }
};

const BIT = { P: 1, G: 2, D: 4 };   // sensor power bits (same as the Arduino sketch)

let waitSeq = null, waitSensor = null, waitUntil = 0;

function renderMaint() {
    const inMaint = S.state === 'MAINTENANCE' && S.online;
    $('maintPanel').classList.toggle('locked', !inMaint);
    $('maintNotice').classList.toggle('hidden', inMaint);
    $('btnGoMaint').style.display = S.online ? '' : 'none';
    $('maintNotice').firstElementChild.textContent = S.online
        ? 'Controls are locked. Switch to MAINTENANCE mode to use them.'
        : 'The ESP-01S is offline, so the controls are locked.';

    Object.keys(TESTS).forEach(id => {
        const keys = TESTS[id].keys;
        const at = S.checkAt[id];
        const got = keys.filter(k => S.check[k[0]] !== null).length;

        let text = 'Not tested', cls = 'na';
        if (at) {
            if (got === keys.length) { text = 'Working'; cls = 'ok'; }
            else if (got > 0) { text = 'Partial'; cls = 'warn'; }
            else { text = 'No data'; cls = 'danger'; }
        }
        setText('res-' + id, text);
        $('res-' + id).className = 'st-result ' + cls;
        $('val-' + id).innerHTML = at
            ? keys.map(k => `${k[1]}: <b>${fmt(S.check[k[0]], k[2])}</b> ${LIMITS[k[0]].unit}`).join('<br>')
            : '--';
        setText('at-' + id, at ? 'Tested ' + fmtDT(at) : 'Not tested yet');

        const bit = BIT[id], on = (S.pwrOn & bit) !== 0, wantOn = (S.pwrCmd & bit) !== 0;
        const pw = $('pw-' + id);
        pw.textContent = (wantOn !== on) ? 'Power: switching...' : (on ? 'Power: ON' : 'Power: OFF');
        pw.className = 'muted' + (on && wantOn ? ' pw-on' : '');
        document.querySelector(`[data-power="${id}"]`).textContent = wantOn ? 'Turn off' : 'Turn on';
    });
    updateTestButtons();

    const switching = S.buzCmd !== (S.buzOn ? 1 : 0);
    const bs = $('buzState');
    bs.textContent = switching ? 'Switching...' : (S.buzOn ? 'ON' : 'OFF');
    bs.className = 'actuator-state' + (S.buzOn ? ' on' : '');
    bs.closest('.actuator').classList.toggle('sounding', S.buzOn);
}

function updateTestButtons() {
    const waiting = waitSeq !== null && S.checkSeq < waitSeq && Date.now() < waitUntil;
    if (!waiting && waitSeq !== null && S.checkSeq < waitSeq) {
        setText('checkInfo', 'No answer from the device. Try again.');
    }
    if (!waiting) waitSeq = null;

    document.querySelectorAll('[data-test]').forEach(b => {
        b.disabled = waiting;
        const all = b.dataset.test === 'A';
        b.textContent = (waiting && waitSensor === b.dataset.test) ? 'Testing...' : (all ? 'Test all sensors' : 'Test');
    });
}

document.querySelectorAll('[data-test]').forEach(b => {
    b.onclick = async () => {
        try {
            const r = await post({ action: 'read', sensor: b.dataset.test });
            waitSeq = Number(r.seq);
            waitSensor = b.dataset.test;
            waitUntil = Date.now() + 20000;
            setText('checkInfo', '');
            if (S) updateTestButtons();
        } catch (e) { /* the next refresh shows the real state */ }
    };
});

document.querySelectorAll('[data-power]').forEach(b => {
    b.onclick = () => {
        const id = b.dataset.power;
        const turnOn = (S.pwrCmd & BIT[id]) === 0;
        post({ action: 'power', sensor: id, value: turnOn ? 1 : 0 }).then(refresh).catch(() => {});
    };
});

$('btnBuzOn').onclick = () => post({ action: 'buzzer', value: 1 }).then(refresh).catch(() => {});
$('btnBuzOff').onclick = () => post({ action: 'buzzer', value: 0 }).then(refresh).catch(() => {});
$('btnBeep').onclick = () => post({ action: 'beep' }).catch(() => {});


/* =====================================================
   SLEEP
===================================================== */

function renderSleep() {
    const asleep = S.state === 'SLEEP';
    const goingToSleep = S.desired === 'SLEEP' && !asleep;
    const waking = asleep && S.desired !== 'SLEEP';

    const el = $('sleepState');
    el.textContent = asleep ? 'ASLEEP' : 'AWAKE';
    el.className = 'sleep-state' + (asleep ? ' asleep' : '');

    let since = `Last change: ${fmtDT(S.changedAt)}`;
    if (goingToSleep) since = 'Going to sleep...';
    else if (waking) since = 'Waking up...';
    setText('sleepSince', since);

    $('btnSleep').disabled = asleep || S.desired === 'SLEEP';
    $('btnWake').disabled = !asleep && S.desired !== 'SLEEP';
}

async function loadSleepLog() {
    try {
        const rows = await get({ action: 'sleeplog' });
        $('sleepBody').innerHTML = rows.length ? rows.map(r => {
            const open = r.wake_time === null;
            const dur = open ? `${fmtDur(Number(r.ongoing))} (sleeping now)` : fmtDur(Number(r.duration_sec));
            return `<tr><td>${fmtDT(r.sleep_start)}</td><td>${open ? '--' : fmtDT(r.wake_time)}</td><td>${dur}</td></tr>`;
        }).join('') : '<tr><td class="empty" colspan="3">No sleep periods yet.</td></tr>';
    } catch (e) { /* keep the old table */ }
}


/* =====================================================
   AUTO LOG
===================================================== */

async function loadAutoLog() {
    try {
        const rows = await get({ action: 'autolog' });
        $('autoBody').innerHTML = rows.length ? rows.map(r => {
            const open = r.end_time === null;
            const date = String(r.start_time).slice(0, 10);
            const start = String(r.start_time).slice(11, 19);
            // show the date too if the session ended on another day
            const end = open ? '--'
                : (String(r.end_time).slice(0, 10) === date ? String(r.end_time).slice(11, 19) : fmtDT(r.end_time));
            const dur = open ? `${fmtDur(Number(r.ongoing))} (running now)` : fmtDur(Number(r.duration_sec));
            return `<tr><td>${date}</td><td>${start}</td><td>${end}</td><td>${dur}</td></tr>`;
        }).join('') : '<tr><td class="empty" colspan="4">No AUTO periods yet.</td></tr>';
    } catch (e) { /* keep the old table */ }
}


/* =====================================================
   MODE BUTTONS + NAVIGATION
===================================================== */

async function setMode(m) {
    try { await post({ action: 'mode', value: m }); } catch (e) { /* shown by refresh */ }
    refresh();
}

document.querySelectorAll('#modeSwitch button').forEach(b => {
    b.onclick = () => setMode(b.dataset.mode);
});
$('btnGoMaint').onclick = () => setMode('MAINTENANCE');
$('btnSleep').onclick = () => setMode('SLEEP');
$('btnWake').onclick = () => setMode('AUTO');

function showPage(p) {
    page = p;
    document.querySelectorAll('.page').forEach(el => el.classList.toggle('active', el.id === 'page-' + p));
    document.querySelectorAll('.menu-item').forEach(a => a.classList.toggle('active', a.dataset.page === p));
    if (p === 'log') { logOffset = 0; loadLog(); }
    if (p === 'sleep') loadSleepLog();
    if (p === 'autolog') loadAutoLog();
}

document.querySelectorAll('.menu-item').forEach(a => {
    a.onclick = e => {
        e.preventDefault();
        history.replaceState(null, '', '#' + a.dataset.page);
        showPage(a.dataset.page);
    };
});

const startPage = location.hash.slice(1);
if (['dashboard', 'log', 'maint', 'sleep', 'autolog'].includes(startPage)) showPage(startPage);

setInterval(refresh, 2000);
refresh();
