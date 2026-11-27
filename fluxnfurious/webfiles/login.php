<?php
require __DIR__ . '/auth.php';
auth_start();
if (current_user()) { header('Location: index.php'); exit; }

$mode     = (($_POST['action'] ?? $_GET['tab'] ?? '') === 'signup') ? 'signup' : 'login';
$error    = '';
$username = '';

if ($_SERVER['REQUEST_METHOD'] === 'POST') {
  $username = trim((string)($_POST['username'] ?? ''));
  $password = (string)($_POST['password'] ?? '');

  if (!csrf_ok($_POST['csrf'] ?? '')) {
    $error = 'This page expired. Please try again.';
  } elseif ($mode === 'signup') {
    $confirm = (string)($_POST['confirm'] ?? '');
    if (!preg_match('/^[A-Za-z0-9_.-]{3,30}$/', $username)) {
      $error = 'Username must be 3-30 characters: letters, numbers, dot, dash or underscore.';
    } elseif (strlen($password) < 8) {
      $error = 'Password must be at least 8 characters.';
    } elseif (strlen($password) > 72) {
      $error = 'Password can be at most 72 characters.';
    } elseif ($password !== $confirm) {
      $error = 'The two passwords do not match.';
    } elseif ($SIGNUP_CODE !== '' && !hash_equals($SIGNUP_CODE, (string)($_POST['code'] ?? ''))) {
      $error = 'Wrong signup code.';
    } else {
      $db   = db();
      $hash = password_hash($password, PASSWORD_DEFAULT);
      $s    = $db->prepare("INSERT INTO users (username, password_hash) VALUES (?, ?)");
      $s->bind_param('ss', $username, $hash);
      if ($s->execute()) {
        login_user($s->insert_id, $username);
        header('Location: index.php');
        exit;
      }
      $error = ($s->errno === 1062) ? 'That username is already taken.' : 'Could not create the account.';
    }
  } else {
    $db = db();
    $s  = $db->prepare("SELECT id, username, password_hash FROM users WHERE username = ?");
    $s->bind_param('s', $username);
    $s->execute();
    $u = $s->get_result()->fetch_assoc();
    if ($u && password_verify($password, $u['password_hash'])) {
      $db->query("UPDATE users SET last_login=NOW() WHERE id=" . (int)$u['id']);
      login_user($u['id'], $u['username']);
      header('Location: index.php');
      exit;
    }
    usleep(400000);                                       // slows down password guessing
    $error = 'Wrong username or password.';
  }
}
?>
<!DOCTYPE html>
<html lang="en">
<head>
    <link rel="icon" href="data:,">
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title><?= $mode === 'signup' ? 'Sign up' : 'Log in' ?> - Flux 'n' Furious</title>
    <script src="theme.js"></script>
    <link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/font-awesome/6.5.1/css/all.min.css">
    <link rel="stylesheet" href="style.css">
    <link rel="stylesheet" href="style2.css">
    <link rel="stylesheet" href="style3.css">
</head>
<body>
<div class="auth-wrap">

    <button class="theme-toggle auth-theme" id="themeToggle" type="button" aria-label="Toggle light and dark mode"></button>

    <div class="auth-card">
        <div class="auth-brand"><i class="fas fa-bolt"></i><span>Flux 'n' Furious</span></div>
        <p class="auth-sub">Automated IoT Workstation Guard</p>

        <div class="auth-tabs">
            <a href="login.php?tab=login"  class="<?= $mode === 'login'  ? 'active' : '' ?>">Log in</a>
            <a href="login.php?tab=signup" class="<?= $mode === 'signup' ? 'active' : '' ?>">Sign up</a>
        </div>

        <?php if ($error): ?>
            <div class="auth-error" role="alert"><i class="fas fa-circle-exclamation"></i> <?= h($error) ?></div>
        <?php endif; ?>

        <form method="post" action="login.php">
            <input type="hidden" name="csrf" value="<?= h(csrf_token()) ?>">
            <input type="hidden" name="action" value="<?= $mode ?>">

            <label class="field">
                <span>Username</span>
                <input type="text" name="username" value="<?= h($username) ?>" maxlength="30" required autofocus
                       autocomplete="username">
            </label>

            <label class="field">
                <span>Password</span>
                <input type="password" name="password" required
                       autocomplete="<?= $mode === 'signup' ? 'new-password' : 'current-password' ?>">
                <?php if ($mode === 'signup'): ?><small>At least 8 characters.</small><?php endif; ?>
            </label>

            <?php if ($mode === 'signup'): ?>
                <label class="field">
                    <span>Confirm password</span>
                    <input type="password" name="confirm" required autocomplete="new-password">
                </label>
                <?php if ($SIGNUP_CODE !== ''): ?>
                    <label class="field">
                        <span>Signup code</span>
                        <input type="password" name="code" required autocomplete="off">
                    </label>
                <?php endif; ?>
            <?php endif; ?>

            <button class="btn btn-primary" type="submit">
                <?= $mode === 'signup' ? '<i class="fas fa-user-plus"></i> Create account' : '<i class="fas fa-right-to-bracket"></i> Log in' ?>
            </button>
        </form>
    </div>

</div>
</body>
</html>
