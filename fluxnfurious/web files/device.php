<?php
// Called by the ESP-01S every ~2 s.
// Receives: device state, buzzer/alarm status, live readings, sensor-check results.
// Replies:  OK;<desired mode>;<buzzer cmd>;<read counter>;<beep counter>;<sensor to test>;<sensor power mask>;<fan cmd>;<led cmd>
require __DIR__ . '/db.php';

if (($_POST['key'] ?? '') !== $API_KEY) { http_response_code(403); exit("forbidden"); }

$db  = db();
$st  = $_POST['st'] ?? '';
$st  = in_array($st, ['AUTO', 'MAINTENANCE', 'SLEEP'], true) ? $st : null;
$buz = ((int)($_POST['buz'] ?? 0)) ? 1 : 0;
$alm = max(0, min(255, (int)($_POST['alm'] ?? 0)));
$pwr = max(0, min(7, (int)($_POST['pwr'] ?? 7)));
$fan  = max(0, min(3, (int)($_POST['fan'] ?? 0)));            // fan level 0 off, 1 slow, 2 medium, 3 fast
$fanp = max(0, min(100, (int)($_POST['fanp'] ?? 0)));         // fan speed in percent
$led  = in_array($_POST['led'] ?? 'O', ['O', 'G', 'Y', 'R', 'B'], true) ? $_POST['led'] : 'O';
if ($st === 'SLEEP') { $buz = 0; $alm = 0; $pwr = 0; $fan = 0; $fanp = 0; $led = 'O'; }

server_heartbeat($db);              // closes the open AUTO / SLEEP log rows if the server was down

$db->begin_transaction();
$row = $db->query("SELECT * FROM device_status WHERE id=1 FOR UPDATE")->fetch_assoc();

// Mode change while the server is running: the row of the mode that was left gets its end time and duration
// (AUTO log when leaving AUTO, sleep log when leaving SLEEP).
// If the server was down instead, server_heartbeat() above already closed the rows with the time of the stop.
if ($st !== null && $st !== $row['device_state']) {
  $db->query("UPDATE device_status SET device_state='$st', state_changed_at=NOW() WHERE id=1");
  if ($row['device_state'] === 'SLEEP') {
    $db->query("UPDATE sleep_log
                SET wake_time=NOW(), duration_sec=TIMESTAMPDIFF(SECOND, sleep_start, NOW())
                WHERE wake_time IS NULL");
  }
  if ($row['device_state'] === 'AUTO') {
    $db->query("UPDATE auto_log
                SET end_time=NOW(), duration_sec=TIMESTAMPDIFF(SECOND, start_time, NOW())
                WHERE end_time IS NULL");
  }
}

// While the device is in AUTO (or SLEEP) there must be one open row in that log (start set, end empty).
// This also starts a new row after a server stop, if the device is still in that mode.
$curState = $st ?? $row['device_state'];
if ($curState === 'AUTO') {
  $open = $db->query("SELECT id FROM auto_log WHERE end_time IS NULL LIMIT 1")->fetch_assoc();
  if (!$open) $db->query("INSERT INTO auto_log (start_time) VALUES (NOW())");
}
if ($curState === 'SLEEP') {
  $open = $db->query("SELECT id FROM sleep_log WHERE wake_time IS NULL LIMIT 1")->fetch_assoc();
  if (!$open) $db->query("INSERT INTO sleep_log (sleep_start) VALUES (NOW())");
}

$db->query("UPDATE device_status SET last_seen=NOW(), buzzer_on=$buz, alarm_mask=$alm, pwr_on=$pwr,
            fan_level=$fan, fan_pct=$fanp, led_state='$led' WHERE id=1");

// Live reading (AUTO)
if ($v = parse_vals($_POST['live'] ?? '')) {
  $s = $db->prepare("UPDATE live_reading SET updated_at=NOW(), pm1=?, pm25=?, pm10=?, eco2=?, tvoc=?,
                     temperature=?, humidity=? WHERE kind=1");
  $s->bind_param("ddddddd", ...$v);
  $s->execute();
}

// Sensor test result (MAINTENANCE). Values sent as X were not tested: keep their old result.
$parts = explode(',', $_POST['chk'] ?? '');
if (count($parts) === 7) {
  $names  = ['pm1', 'pm25', 'pm10', 'eco2', 'tvoc', 'temperature', 'humidity'];
  $groups = ['pms_at' => [0, 1, 2], 'sgp_at' => [3, 4], 'dht_at' => [5, 6]];
  $sets = []; $types = ''; $vals = [];
  foreach ($parts as $i => $p) {
    if ($p === 'X') continue;
    $sets[] = $names[$i] . '=?';
    $types .= 'd';
    $vals[] = num_or_null($p);
  }
  foreach ($groups as $col => $idx) {
    foreach ($idx as $i) { if ($parts[$i] !== 'X') { $sets[] = "$col=NOW()"; break; } }
  }
  if ($sets) {
    $seq = (int)($_POST['seq'] ?? 0);
    $s = $db->prepare("UPDATE live_reading SET updated_at=NOW(), seq=?, " . implode(', ', $sets) . " WHERE kind=2");
    $s->bind_param('i' . $types, $seq, ...$vals);
    $s->execute();
  }
}

$row = $db->query("SELECT desired_mode, buzzer_cmd, read_req, beep_req, read_sensor, pwr_cmd, fan_cmd, led_cmd FROM device_status WHERE id=1")->fetch_assoc();
$db->commit();

// OK;mode;buzzer cmd;read counter;beep counter;sensor to test
echo "OK;{$row['desired_mode']};{$row['buzzer_cmd']};{$row['read_req']};{$row['beep_req']};{$row['read_sensor']};{$row['pwr_cmd']};{$row['fan_cmd']};{$row['led_cmd']}";
