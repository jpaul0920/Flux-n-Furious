<?php
$host = "localhost";
$db   = "sensor_db";
$user = "root";
$pass = "";
$API_KEY = "change_this_secret";

if (($_POST['key'] ?? '') !== $API_KEY) {
  http_response_code(403);
  exit("forbidden");
}

function n($k) {
  return (isset($_POST[$k]) && is_numeric($_POST[$k])) ? (float)$_POST[$k] : null;
}

// Device timestamp "YYYY-MM-DDTHH:MM:SS"; fall back to server time if invalid
$ts  = $_POST['ts'] ?? '';
$dt  = DateTime::createFromFormat('Y-m-d\TH:i:s', $ts);
$rec = ($dt && $dt->format('Y-m-d\TH:i:s') === $ts)
       ? $dt->format('Y-m-d H:i:s')
       : date('Y-m-d H:i:s');

$conn = new mysqli($host, $user, $pass, $db);
if ($conn->connect_error) { http_response_code(500); exit("db error"); }

$stmt = $conn->prepare(
  "INSERT INTO readings (recorded_at, pm1, pm25, pm10, eco2, tvoc, temperature, humidity)
   VALUES (?,?,?,?,?,?,?,?)
   ON DUPLICATE KEY UPDATE id = id"
);
$pm1 = n('pm1'); $pm25 = n('pm25'); $pm10 = n('pm10');
$eco2 = n('eco2'); $tvoc = n('tvoc'); $t = n('temp'); $h = n('hum');
$stmt->bind_param("sddddddd", $rec, $pm1, $pm25, $pm10, $eco2, $tvoc, $t, $h);
if (!$stmt->execute()) { http_response_code(500); exit("db error"); }
echo "OK";