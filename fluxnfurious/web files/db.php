<?php
$DB_HOST = "localhost";
$DB_NAME = "sensor_db";
$DB_USER = "root";
$DB_PASS = "";
$API_KEY = "change_this_secret";   // must match the ESP-01S code

// If no request at all (the ESP-01S asks every ~2 s, the dashboard too) reaches the server for
// more than this many seconds, the server (Apache or MySQL) counts as having been down.
$OUTAGE_GAP = 15;

function db() {
  global $DB_HOST, $DB_USER, $DB_PASS, $DB_NAME;
  mysqli_report(MYSQLI_REPORT_OFF);
  $c = @new mysqli($DB_HOST, $DB_USER, $DB_PASS, $DB_NAME);
  if ($c->connect_error) { http_response_code(500); exit("db error"); }
  $c->set_charset("utf8mb4");
  return $c;
}

// Call at the start of device.php and api.php.
// MySQL cannot write anything while it is down, so a server stop is found out when the first request
// arrives afterwards: the open AUTO and SLEEP log rows are then closed with the last time the server
// was known to be running (server_seen) as end time and duration.
function server_heartbeat($db) {
  global $OUTAGE_GAP;
  $r   = $db->query("SELECT server_seen, TIMESTAMPDIFF(SECOND, server_seen, NOW()) AS gap FROM device_status WHERE id=1");
  $row = $r ? $r->fetch_assoc() : null;
  if ($row && $row['server_seen'] !== null && (int)$row['gap'] > $OUTAGE_GAP) {
    $t = $row['server_seen'];
    $s = $db->prepare("UPDATE auto_log SET end_time=?, duration_sec=TIMESTAMPDIFF(SECOND, start_time, ?)
                       WHERE end_time IS NULL AND start_time <= ?");
    $s->bind_param('sss', $t, $t, $t);
    $s->execute();
    $s = $db->prepare("UPDATE sleep_log SET wake_time=?, duration_sec=TIMESTAMPDIFF(SECOND, sleep_start, ?)
                       WHERE wake_time IS NULL AND sleep_start <= ?");
    $s->bind_param('sss', $t, $t, $t);
    $s->execute();
  }
  $db->query("UPDATE device_status SET server_seen=NOW() WHERE id=1");
}

function num_or_null($x) { return is_numeric($x) ? (float)$x : null; }

// "pm1,pm25,pm10,eco2,tvoc,temp,hum" -> array of 7 floats (NA -> null) or null if malformed
function parse_vals($s) {
  $p = explode(',', (string)$s);
  return count($p) === 7 ? array_map('num_or_null', $p) : null;
}
