<?php
// JSON API for the website (dashboard).
require __DIR__ . '/db.php';
require __DIR__ . '/auth.php';
api_guard();                       // only logged-in users (401 otherwise)
header('Content-Type: application/json');
header('Cache-Control: no-store');

$db     = db();
$action = $_REQUEST['action'] ?? 'status';

function out($d) { echo json_encode($d); exit; }
function rows($res) { $a = []; while ($r = $res->fetch_assoc()) $a[] = $r; return $a; }

if ($_SERVER['REQUEST_METHOD'] === 'GET') {

  // Everything the dashboard needs in one call
  if ($action === 'status') {
    $s = $db->query("SELECT *, TIMESTAMPDIFF(SECOND, last_seen, NOW()) AS seen_ago
                     FROM device_status WHERE id=1")->fetch_assoc();
    $live = $db->query("SELECT *, TIMESTAMPDIFF(SECOND, updated_at, NOW()) AS age
                        FROM live_reading WHERE kind=1")->fetch_assoc();
    $chk  = $db->query("SELECT *, TIMESTAMPDIFF(SECOND, updated_at, NOW()) AS age
                        FROM live_reading WHERE kind=2")->fetch_assoc();
    out(['status' => $s, 'live' => $live, 'check' => $chk]);
  }

  // Data log table (newest first)
  if ($action === 'log') {
    $limit  = max(1, min(200, (int)($_GET['limit'] ?? 20)));
    $offset = max(0, (int)($_GET['offset'] ?? 0));
    $total  = (int)$db->query("SELECT COUNT(*) c FROM readings")->fetch_assoc()['c'];
    $r = $db->query("SELECT id, COALESCE(recorded_at, created_at) AS t, pm1, pm25, pm10, eco2, tvoc,
                            temperature, humidity
                     FROM readings ORDER BY t DESC, id DESC LIMIT $limit OFFSET $offset");
    out(['total' => $total, 'rows' => rows($r)]);
  }

  // Sleep log table
  if ($action === 'sleeplog') {
    $r = $db->query("SELECT id, sleep_start, wake_time, duration_sec,
                            TIMESTAMPDIFF(SECOND, sleep_start, NOW()) AS ongoing
                     FROM sleep_log ORDER BY id DESC LIMIT 50");
    out(rows($r));
  }

  // AUTO mode log table
  if ($action === 'autolog') {
    $r = $db->query("SELECT id, start_time, end_time, duration_sec,
                            TIMESTAMPDIFF(SECOND, start_time, NOW()) AS ongoing
                     FROM auto_log ORDER BY id DESC LIMIT 50");
    out(rows($r));
  }
}

if ($_SERVER['REQUEST_METHOD'] === 'POST') {

  // Request a mode: AUTO, MAINTENANCE or SLEEP (SLEEP -> AUTO is the wake command)
  if ($action === 'mode') {
    $m = $_POST['value'] ?? '';
    if (!in_array($m, ['AUTO', 'MAINTENANCE', 'SLEEP'], true)) { http_response_code(400); out(['error' => 'bad mode']); }
    $db->query("UPDATE device_status SET desired_mode='$m', buzzer_cmd=0, pwr_cmd=0 WHERE id=1");
    out(['ok' => true]);
  }

  // Manual buzzer on/off (MAINTENANCE)
  if ($action === 'buzzer') {
    $v = ((int)($_POST['value'] ?? 0)) ? 1 : 0;
    $db->query("UPDATE device_status SET buzzer_cmd=$v WHERE id=1");
    out(['ok' => true]);
  }

  // Switch one sensor's power on/off (MAINTENANCE): sensor P / G / D, value 1 = on, 0 = off
  if ($action === 'power') {
    $bit = ['P' => 1, 'G' => 2, 'D' => 4][$_POST['sensor'] ?? ''] ?? 0;
    if (!$bit) { http_response_code(400); out(['error' => 'bad sensor']); }
    if ((int)($_POST['value'] ?? 0)) $db->query("UPDATE device_status SET pwr_cmd=(pwr_cmd | $bit) WHERE id=1");
    else                             $db->query("UPDATE device_status SET pwr_cmd=(pwr_cmd & " . (7 - $bit) . ") WHERE id=1");
    out(['ok' => true]);
  }

  // Ask for a fresh reading of one sensor (MAINTENANCE): A all, P PMS7003, G SGP30, D DHT22
  if ($action === 'read') {
    $sn = $_POST['sensor'] ?? 'A';
    if (!in_array($sn, ['A', 'P', 'G', 'D'], true)) $sn = 'A';
    $db->query("UPDATE device_status SET read_req=read_req+1, read_sensor='$sn', pwr_cmd=(pwr_cmd | " . ['A' => 7, 'P' => 1, 'G' => 2, 'D' => 4][$sn] . ") WHERE id=1");
    $seq = (int)$db->query("SELECT read_req FROM device_status WHERE id=1")->fetch_assoc()['read_req'];
    out(['seq' => $seq]);
  }

  // Short test beep (MAINTENANCE)
  if ($action === 'beep') {
    $db->query("UPDATE device_status SET beep_req=beep_req+1 WHERE id=1");
    out(['ok' => true]);
  }
}

http_response_code(400);
out(['error' => 'unknown action']);
