<?php
$DB_HOST = "localhost";
$DB_NAME = "sensor_db";
$DB_USER = "root";
$DB_PASS = "";
$API_KEY = "change_this_secret";   // must match the ESP-01S code

function db() {
  global $DB_HOST, $DB_USER, $DB_PASS, $DB_NAME;
  mysqli_report(MYSQLI_REPORT_OFF);
  $c = @new mysqli($DB_HOST, $DB_USER, $DB_PASS, $DB_NAME);
  if ($c->connect_error) { http_response_code(500); exit("db error"); }
  $c->set_charset("utf8mb4");
  return $c;
}

function num_or_null($x) { return is_numeric($x) ? (float)$x : null; }

// "pm1,pm25,pm10,eco2,tvoc,temp,hum" -> array of 7 floats (NA -> null) or null if malformed
function parse_vals($s) {
  $p = explode(',', (string)$s);
  return count($p) === 7 ? array_map('num_or_null', $p) : null;
}
