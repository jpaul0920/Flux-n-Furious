<?php
// Login helpers shared by login.php, logout.php, index.php and api.php.
require_once __DIR__ . '/db.php';

// Optional: if you put a code here, people must type it to create an account.
// Leave it '' to let anyone who can open the website sign up.
$SIGNUP_CODE = '';

function h($s) { return htmlspecialchars((string)$s, ENT_QUOTES, 'UTF-8'); }

function auth_start() {
  if (session_status() === PHP_SESSION_ACTIVE) return;
  ini_set('session.gc_maxlifetime', '28800');            // server keeps the login for 8 hours
  $dir = rtrim(str_replace('\\', '/', dirname($_SERVER['SCRIPT_NAME'])), '/') . '/';
  session_name('fnf_session');
  session_set_cookie_params([
    'lifetime' => 0,                                      // cookie ends when the browser is closed
    'path'     => $dir,
    'httponly' => true,
    'samesite' => 'Lax',
    'secure'   => !empty($_SERVER['HTTPS']),
  ]);
  session_start();
}

function current_user() {
  auth_start();
  if (empty($_SESSION['uid'])) return null;
  return ['id' => (int)$_SESSION['uid'], 'username' => (string)$_SESSION['uname']];
}

function login_user($id, $name) {
  auth_start();
  session_regenerate_id(true);
  $_SESSION['uid']   = (int)$id;
  $_SESSION['uname'] = (string)$name;
  unset($_SESSION['csrf']);
}

// For pages (index.php): send visitors who are not logged in to the login page
function require_login() {
  $u = current_user();
  if (!$u) { header('Location: login.php'); exit; }
  session_write_close();                                  // do not lock the session file
  header('Cache-Control: no-store');
  return $u;
}

// For api.php: answer 401 so the dashboard can redirect to the login page
function api_guard() {
  if (!current_user()) {
    http_response_code(401);
    header('Content-Type: application/json');
    echo json_encode(['error' => 'login required']);
    exit;
  }
  session_write_close();
}

function csrf_token() {
  auth_start();
  if (empty($_SESSION['csrf'])) $_SESSION['csrf'] = bin2hex(random_bytes(32));
  return $_SESSION['csrf'];
}

function csrf_ok($t) {
  auth_start();
  return !empty($_SESSION['csrf']) && is_string($t) && hash_equals($_SESSION['csrf'], $t);
}
