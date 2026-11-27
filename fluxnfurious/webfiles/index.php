<?php
require __DIR__ . '/auth.php';
$user = require_login();   // not logged in -> login.php
?>
<!DOCTYPE html>
<html lang="en">

<head>
    <link rel="icon" href="data:,">
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">

    <title>Flux 'n' Furious Dashboard</title>

    <script src="theme.js"></script>
    <link rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/font-awesome/6.5.1/css/all.min.css">
    <link rel="stylesheet" href="style.css">
    <link rel="stylesheet" href="style2.css">
    <link rel="stylesheet" href="style3.css">
</head>

<body>

<div class="container">

    <!-- ================= SIDEBAR ================= -->
    <aside class="sidebar">

        <div class="brand">
            <div class="brand-name">
                <i class="fas fa-bolt"></i>
                <span>Flux 'n'<br>Furious</span>
            </div>

            <div class="system-status" id="sideStatus">
                <span class="status-dot" id="sideDot"></span>
                <span id="sideText">Connecting...</span>
            </div>
        </div>

        <nav class="menu">
            <a href="#dashboard" class="menu-item active" data-page="dashboard">
                <i class="fas fa-chart-line"></i><span>Dashboard</span>
            </a>
            <a href="#log" class="menu-item" data-page="log">
                <i class="fas fa-table-list"></i><span>Data Log</span>
            </a>
            <a href="#maint" class="menu-item" data-page="maint">
                <i class="fas fa-screwdriver-wrench"></i><span>Maintenance</span>
            </a>
            <a href="#sleep" class="menu-item" data-page="sleep">
                <i class="fas fa-moon"></i><span>Sleep</span>
            </a>
            <a href="#autolog" class="menu-item" data-page="autolog">
                <i class="fas fa-clock-rotate-left"></i><span>Auto Log</span>
            </a>
        </nav>

    </aside>


    <!-- ================= MAIN ================= -->
    <main class="main-content">

        <header class="header">
            <div class="header-text">
                <h1>FLUX 'N' FURIOUS</h1>
                <p>Automated IoT Workstation Guard for Solder Fume Detection and Air Quality Management</p>
            </div>

            <div class="header-right">
                <div class="account-bar">
                    <button class="theme-toggle" id="themeToggle" type="button" aria-label="Toggle light and dark mode"></button>
                    <span class="user-chip"><i class="fas fa-user"></i><span><?= h($user['username']) ?></span></span>
                    <a href="logout.php" class="btn"><i class="fas fa-right-from-bracket"></i> Log out</a>
                </div>
                <div class="clock">
                    <div id="time">00:00:00</div>
                    <div id="date">Loading...</div>
                </div>
            </div>
        </header>


        <!-- MODE SWITCH -->
        <section class="mode-bar">
            <div class="mode-switch" id="modeSwitch">
                <button data-mode="AUTO"><i class="fas fa-play"></i> AUTO</button>
                <button data-mode="MAINTENANCE"><i class="fas fa-screwdriver-wrench"></i> MAINTENANCE</button>
                <button data-mode="SLEEP"><i class="fas fa-moon"></i> SLEEP</button>
            </div>
            <div class="mode-info" id="modeInfo">Connecting to the device...</div>
        </section>


        <!-- =========================================================
             PAGE: DASHBOARD
        ========================================================== -->
        <section class="page active" id="page-dashboard">

            <section class="section-header">
                <h2><i class="fas fa-wave-square"></i> Live Monitoring</h2>
                <p id="liveInfo">Real-time workstation environmental conditions</p>
            </section>

            <section class="sensor-grid" id="sensorGrid">

                <!-- PMS7003 -->
                <div class="sensor-card">
                    <div class="sensor-top">
                        <div>
                            <div class="sensor-icon"><i class="fas fa-smog"></i></div>
                            <h3>PM2.5</h3>
                            <span>PMS7003 Particulate Sensor</span>
                        </div>
                        <div class="sensor-status" id="pmStatus">--</div>
                    </div>

                    <div class="sensor-gauge">
                        <div class="gauge-circle pm25-gauge" id="pm25Gauge">
                            <div class="gauge-inner">
                                <strong id="pm25">--</strong>
                                <small>µg/m³</small>
                            </div>
                        </div>
                    </div>

                    <div class="sub-values">
                        <div>PM1.0 <strong id="pm1">--</strong></div>
                        <div>PM10 <strong id="pm10">--</strong></div>
                    </div>

                    <div class="sensor-footer" id="pmFooter"></div>
                </div>

                <!-- SGP30 -->
                <div class="sensor-card">
                    <div class="sensor-top">
                        <div>
                            <div class="sensor-icon"><i class="fas fa-flask"></i></div>
                            <h3>VOC / GAS</h3>
                            <span>SGP30 Gas Sensor</span>
                        </div>
                        <div class="sensor-status" id="vocStatus">--</div>
                    </div>

                    <div class="sensor-gauge">
                        <div class="gauge-circle voc-gauge" id="vocGauge">
                            <div class="gauge-inner">
                                <strong id="voc">--</strong>
                                <small>TVOC ppb</small>
                            </div>
                        </div>
                    </div>

                    <div class="sub-values">
                        <div>eCO2 <strong id="eco2">--</strong> ppm</div>
                    </div>

                    <div class="sensor-footer" id="vocFooter"></div>
                </div>

                <!-- DHT22 -->
                <div class="sensor-card">
                    <div class="sensor-top">
                        <div>
                            <div class="sensor-icon"><i class="fas fa-temperature-half"></i></div>
                            <h3>DHT22</h3>
                            <span>Temperature &amp; Humidity</span>
                        </div>
                        <div class="sensor-status" id="dhtStatus">--</div>
                    </div>

                    <div class="sensor-gauge">
                        <div class="gauge-circle temperature-gauge" id="temperatureGauge">
                            <div class="gauge-inner">
                                <strong id="temperature">--</strong>
                                <small>°C</small>
                            </div>
                        </div>
                    </div>

                    <div class="sub-values">
                        <div>Humidity <strong id="humidity">--</strong> %</div>
                    </div>

                    <div class="sensor-footer" id="dhtFooter"></div>
                </div>

            </section>


            <!-- OVERVIEW -->
            <section class="overview-grid">

                <!-- AIR QUALITY -->
                <div class="overview-card">
                    <div class="overview-title">
                        <span>AIR QUALITY STATUS</span>
                        <i class="fas fa-wind"></i>
                    </div>
                    <div class="air-quality">
                        <div class="quality-circle" id="aqCircle"><i class="fas fa-check" id="aqIcon"></i></div>
                        <div>
                            <h2 id="aqTitle">--</h2>
                            <p id="aqText">Waiting for data.</p>
                        </div>
                    </div>
                </div>

                <!-- BUZZER (replaces the exhaust fan) -->
                <div class="overview-card">
                    <div class="overview-title">
                        <span>BUZZER ALARM</span>
                        <i class="fas fa-bell"></i>
                    </div>
                    <div class="exhaust-status">
                        <div class="buzzer-icon" id="buzIcon"><i class="fas fa-bell"></i></div>
                        <div>
                            <h2 id="buzTitle">--</h2>
                            <p id="buzText">Waiting for data.</p>
                        </div>
                    </div>
                </div>

                <!-- SYSTEM STATUS -->
                <div class="overview-card">
                    <div class="overview-title">
                        <span>SYSTEM STATUS</span>
                        <i class="fas fa-microchip"></i>
                    </div>
                    <div class="system-info">
                        <div><span>PMS7003</span><strong id="stPms">--</strong></div>
                        <div><span>SGP30</span><strong id="stSgp">--</strong></div>
                        <div><span>DHT22</span><strong id="stDht">--</strong></div>
                        <div><span>ESP-01S</span><strong id="stEsp">--</strong></div>
                    </div>
                </div>

                <!-- RECOMMENDATIONS -->
                <div class="overview-card recent-alerts-card">
                    <div class="overview-title">
                        <span>RECOMMENDATIONS &amp; ALERTS</span>
                        <i class="fas fa-lightbulb"></i>
                    </div>
                    <div class="recent-alerts" id="alertList"></div>
                </div>

            </section>
        </section>


        <!-- =========================================================
             PAGE: DATA LOG
        ========================================================== -->
        <section class="page" id="page-log">

            <section class="section-header">
                <h2><i class="fas fa-table-list"></i> Data Log</h2>
                <p>Readings saved to the database every 3 minutes while the system is in AUTO mode.</p>
            </section>

            <div class="panel">
                <div class="table-wrap">
                    <table class="data-table">
                        <thead>
                            <tr>
                                <th>Date &amp; time</th>
                                <th>PM1.0</th>
                                <th>PM2.5</th>
                                <th>PM10</th>
                                <th>eCO2</th>
                                <th>TVOC</th>
                                <th>Temp</th>
                                <th>Humidity</th>
                            </tr>
                        </thead>
                        <tbody id="logBody"></tbody>
                    </table>
                </div>
                <div class="pager">
                    <button class="btn" id="logNewer">Newer</button>
                    <span id="logInfo">--</span>
                    <button class="btn" id="logOlder">Older</button>
                </div>
            </div>
        </section>


        <!-- =========================================================
             PAGE: MAINTENANCE
        ========================================================== -->
        <section class="page" id="page-maint">

            <section class="section-header">
                <h2><i class="fas fa-screwdriver-wrench"></i> Maintenance</h2>
                <p>Test each sensor and output device. Automatic operation is paused in this mode.</p>
            </section>

            <div class="notice" id="maintNotice">
                <span>Controls are locked. Switch to MAINTENANCE mode to use them.</span>
                <button class="btn btn-primary" id="btnGoMaint">Enter maintenance mode</button>
            </div>

            <div class="maint-grid locked" id="maintPanel">

                <div class="panel">
                    <h3>Sensor test</h3>
                    <p class="muted">Test one sensor at a time. The device takes a fresh reading of that sensor only.</p>
                    <div class="sensor-tests">
                        <div class="sensor-test">
                            <div class="st-head">
                                <div>
                                    <div class="st-name"><i class="fas fa-smog"></i> PMS7003</div>
                                    <div class="muted">Particulate sensor (PM1.0, PM2.5, PM10)</div>
                                </div>
                                <div class="st-result na" id="res-P">Not tested</div>
                            </div>
                            <div class="st-values" id="val-P">--</div>
                            <div class="st-power">
                                <span class="muted" id="pw-P">Power: --</span>
                                <button class="btn" data-power="P">Turn on</button>
                            </div>
                            <div class="st-foot">
                                <span class="muted" id="at-P">Not tested yet</span>
                                <button class="btn btn-primary" data-test="P">Test</button>
                            </div>
                        </div>
                        <div class="sensor-test">
                            <div class="st-head">
                                <div>
                                    <div class="st-name"><i class="fas fa-flask"></i> SGP30</div>
                                    <div class="muted">Gas sensor (eCO2, TVOC)</div>
                                </div>
                                <div class="st-result na" id="res-G">Not tested</div>
                            </div>
                            <div class="st-values" id="val-G">--</div>
                            <div class="st-power">
                                <span class="muted" id="pw-G">Power: --</span>
                                <button class="btn" data-power="G">Turn on</button>
                            </div>
                            <div class="st-foot">
                                <span class="muted" id="at-G">Not tested yet</span>
                                <button class="btn btn-primary" data-test="G">Test</button>
                            </div>
                        </div>
                        <div class="sensor-test">
                            <div class="st-head">
                                <div>
                                    <div class="st-name"><i class="fas fa-temperature-half"></i> DHT22</div>
                                    <div class="muted">Temperature &amp; humidity</div>
                                </div>
                                <div class="st-result na" id="res-D">Not tested</div>
                            </div>
                            <div class="st-values" id="val-D">--</div>
                            <div class="st-power">
                                <span class="muted" id="pw-D">Power: --</span>
                                <button class="btn" data-power="D">Turn on</button>
                            </div>
                            <div class="st-foot">
                                <span class="muted" id="at-D">Not tested yet</span>
                                <button class="btn btn-primary" data-test="D">Test</button>
                            </div>
                        </div>
                    </div>
                    <div class="btn-row"><button class="btn" data-test="A">Test all sensors</button></div>
                    <p class="muted" id="checkInfo"></p>
                </div>

                <div class="panel">
                    <h3>Actuator control</h3>
                    <p class="muted">Switch each output device to confirm that it responds.</p>

                    <div class="actuator">
                        <div class="actuator-name"><i class="fas fa-bell"></i> Passive buzzer</div>
                        <div class="actuator-state" id="buzState">OFF</div>
                    </div>
                    <div class="btn-row">
                        <button class="btn btn-primary" id="btnBuzOn">Turn on</button>
                        <button class="btn" id="btnBuzOff">Turn off</button>
                        <button class="btn" id="btnBeep">Test beep</button>
                    </div>
                </div>

            </div>
        </section>


        <!-- =========================================================
             PAGE: SLEEP
        ========================================================== -->
        <section class="page" id="page-sleep">

            <section class="section-header">
                <h2><i class="fas fa-moon"></i> Sleep</h2>
                <p>Put the Arduino into low-power sleep. The ESP-01S stays awake to listen for the wake command.</p>
            </section>

            <div class="panel sleep-panel">
                <div>
                    <div class="sleep-state" id="sleepState">--</div>
                    <p class="muted" id="sleepSince">--</p>
                </div>
                <div class="btn-row">
                    <button class="btn btn-primary" id="btnSleep"><i class="fas fa-moon"></i> Sleep</button>
                    <button class="btn" id="btnWake"><i class="fas fa-sun"></i> Wake</button>
                </div>
            </div>

            <div class="panel">
                <h3>Sleep log</h3>
                <div class="table-wrap">
                    <table class="data-table">
                        <thead>
                            <tr><th>Sleep start</th><th>Wake time</th><th>Duration</th></tr>
                        </thead>
                        <tbody id="sleepBody"></tbody>
                    </table>
                </div>
            </div>
        </section>


        <!-- =========================================================
             PAGE: AUTO LOG
        ========================================================== -->
        <section class="page" id="page-autolog">

            <section class="section-header">
                <h2><i class="fas fa-clock-rotate-left"></i> Auto Log</h2>
                <p>Each period the system ran in AUTO mode: the date, when it started and when it was switched to another mode.</p>
            </section>

            <div class="panel">
                <h3>AUTO mode log</h3>
                <div class="table-wrap">
                    <table class="data-table">
                        <thead>
                            <tr><th>Date</th><th>Start time</th><th>End time</th><th>Duration</th></tr>
                        </thead>
                        <tbody id="autoBody"></tbody>
                    </table>
                </div>
            </div>
        </section>

    </main>

</div>

<script src="script.js"></script>

</body>
</html>
