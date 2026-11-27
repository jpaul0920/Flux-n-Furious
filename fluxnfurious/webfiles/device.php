<?php
// Called by the ESP-01S every ~2 s.
// Receives: device state, buzzer/alarm status, live readings, sensor-check results.
// Replies:  OK;<desired mode>;<buzzer cmd>;<read counter>;<beep counter>;<sensor to test>;<sensor power mask>
require __DIR__ . '/db.php';

if (($_POST['key'] ?? '') !== $API_KEY) { http_response_code(403); exit("forbidden"); }

$db  = db();
$st  = $_POST['st'] ?? '';
$st  = in_array($st, ['AUTO', 'MAINTENANCE', 'SLEEP'], true) ? $st : null;
$buz = ((int)($_POST['buz'] ?? 0)) ? 1 : 0;
$alm = max(0, min(255, (int)($_POST['alm'] ?? 0)));
$pwr = max(0, min(7, (int)($_POST['pwr'] ?? 7)));
if ($st === 'SLEEP') { $buz = 0; $alm = 0; $pwr = 0; }

$db->begin_transaction();
$row = $db->query("SELECT * FROM device_status WHERE id=1 FOR UPDATE")->fetch_assoc();

// State change: keep the sleep log (start, wake time, duration)
if ($st !== null && $st !== $row['device_state']) {
  $db->query("UPDATE device_status SET device_state='$st', state_changed_at=NOW() WHERE id=1");
  if ($row['device_state'] === 'SLEEP') {
    $db->query("UPDATE sleep_log
                SET wake_time=NOW(), duration_sec=TIMESTAMPDIFF(SECOND, sleep_start, NOW())
                WHERE wake_time IS NULL ORDER BY id DESC LIMIT 1");
  }
  if ($st === 'SLEEP') {
    $db->query("INSERT INTO sleep_log (sleep_start) VALUES (NOW())");
  }
  // Leaving AUTO (to MAINTENANCE or SLEEP): close the AUTO session
  if ($row['device_state'] === 'AUTO') {
    $db->query("UPDATE auto_log
                SET end_time=NOW(), duration_sec=TIMESTAMPDIFF(SECOND, start_time, NOW())
                WHERE end_time IS NULL ORDER BY id DESC LIMIT 1");
  }
}

// AUTO log: while the device is in AUTO there must be one open session (start_time set, end_time empty)
if (($st ?? $row['device_state']) === 'AUTO') {
  $open = $db->query("SELECT id FROM auto_log WHERE end_time IS NULL LIMIT 1")->fetch_assoc();
  if (!$open) $db->query("INSERT INTO auto_log (start_time) VALUES (NOW())");
}

$db->query("UPDATE device_status SET last_seen=NOW(), buzzer_on=$buz, alarm_mask=$alm, pwr_on=$pwr WHERE id=1");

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

$row = $db->query("SELECT desired_mode, buzzer_cmd, read_req, beep_req, read_sensor, pwr_cmd FROM device_status WHERE id=1")->fetch_assoc();
$db->commit();

// OK;mode;buzzer cmd;read counter;beep counter;sensor to test
echo "OK;{$row['desired_mode']};{$row['buzzer_cmd']};{$row['read_req']};{$row['beep_req']};{$row['read_sensor']};{$row['pwr_cmd']}";
