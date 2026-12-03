<?php
// JSON API for the website (dashboard).
require __DIR__ . '/db.php';
require __DIR__ . '/auth.php';
api_guard();                       // only logged-in users (401 otherwise)
header('Content-Type: application/json');
header('Cache-Control: no-store');

$db     = db();
server_heartbeat($db);             // closes the open AUTO / SLEEP log rows if the server was down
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

  // Readings for the PDF report: optional date range (YYYY-MM-DD, both ends included),
  // newest 5000 readings of that range, returned oldest first
  if ($action === 'export') {
    $cap   = 5000;
    $where = [];
    $args  = [];
    $from  = (string)($_GET['from'] ?? '');
    $to    = (string)($_GET['to'] ?? '');
    if (preg_match('/^\d{4}-\d{2}-\d{2}$/', $from)) { $where[] = "COALESCE(recorded_at, created_at) >= ?"; $args[] = $from . ' 00:00:00'; }
    if (preg_match('/^\d{4}-\d{2}-\d{2}$/', $to))   { $where[] = "COALESCE(recorded_at, created_at) <= ?"; $args[] = $to . ' 23:59:59'; }
    $w     = $where ? 'WHERE ' . implode(' AND ', $where) : '';
    $types = str_repeat('s', count($args));

    $s = $db->prepare("SELECT COUNT(*) FROM readings $w");
    if ($args) $s->bind_param($types, ...$args);
    $s->execute();
    $total = (int)$s->get_result()->fetch_row()[0];

    $s = $db->prepare("SELECT COALESCE(recorded_at, created_at) AS t, pm1, pm25, pm10, eco2, tvoc,
                              temperature, humidity
                       FROM readings $w ORDER BY t DESC, id DESC LIMIT $cap");
    if ($args) $s->bind_param($types, ...$args);
    $s->execute();
    out(['total' => $total, 'rows' => array_reverse(rows($s->get_result()))]);
  }
}

if ($_SERVER['REQUEST_METHOD'] === 'POST') {

  // Request a mode: AUTO, MAINTENANCE or SLEEP (SLEEP -> AUTO is the wake command)
  if ($action === 'mode') {
    $m = $_POST['value'] ?? '';
    if (!in_array($m, ['AUTO', 'MAINTENANCE', 'SLEEP'], true)) { http_response_code(400); out(['error' => 'bad mode']); }
    $db->query("UPDATE device_status SET desired_mode='$m', buzzer_cmd=0, pwr_cmd=0, fan_cmd=0, led_cmd='B' WHERE id=1");
    out(['ok' => true]);
  }

  // Manual buzzer on/off (MAINTENANCE)
  if ($action === 'buzzer') {
    $v = ((int)($_POST['value'] ?? 0)) ? 1 : 0;
    $db->query("UPDATE device_status SET buzzer_cmd=$v WHERE id=1");
    out(['ok' => true]);
  }

  // Manual fan test (MAINTENANCE): 0 off, 1 slow, 2 medium, 3 fast
  if ($action === 'fan') {
    $v = max(0, min(3, (int)($_POST['value'] ?? 0)));
    $db->query("UPDATE device_status SET fan_cmd=$v WHERE id=1");
    out(['ok' => true]);
  }

  // Manual LED test (MAINTENANCE): O off, G green, Y yellow, R red, B default blinking
  if ($action === 'led') {
    $c = $_POST['value'] ?? 'B';
    if (!in_array($c, ['O', 'G', 'Y', 'R', 'B'], true)) { http_response_code(400); out(['error' => 'bad colour']); }
    $db->query("UPDATE device_status SET led_cmd='$c' WHERE id=1");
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
