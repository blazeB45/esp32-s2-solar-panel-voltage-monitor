<?php
// Get parameters from URL
$device = $_GET['device'] ?? 'unknown';
// Only letters, digits, underscore and dash: the dashboard shows this name as HTML
if (!preg_match('/^[A-Za-z0-9_-]{1,16}$/', $device)) {
    http_response_code(400);
    echo json_encode(['error' => 'Invalid device name']);
    exit;
}
$voltage = floatval($_GET['voltage'] ?? 0);
$rssi = intval($_GET['rssi'] ?? 0);
$timestamp = intval($_GET['timestamp'] ?? time());
$ip = $_GET['ip'] ?? '0.0.0.0';  // Get IP address from ESP32

// Reject impossible voltage values (0-60V is reasonable for solar panels)
if ($voltage < 0 || $voltage > 60) {
    http_response_code(400);
    echo json_encode(['error' => 'Invalid voltage value: ' . $voltage]);
    exit;
}

$dateStr = date('Y-m-d H:i:s', $timestamp);

// File paths
$logFile = '/var/www/pv-monitor/data/readings.log';
$dataFile = '/var/www/pv-monitor/data/latest_readings.json';
$historyFile = '/var/www/pv-monitor/data/history.json';

// Log to file with IP
$logEntry = $dateStr . " | $device | IP: $ip | Voltage: {$voltage}V | RSSI: $rssi\n";
file_put_contents($logFile, $logEntry, FILE_APPEND | LOCK_EX);

// Update latest readings
$readings = [];
if (file_exists($dataFile)) {
    $content = file_get_contents($dataFile);
    $readings = json_decode($content, true);
    if (!is_array($readings)) $readings = [];
}

$readings[$device] = [
    'voltage' => $voltage,
    'rssi' => $rssi,
    'timestamp' => $timestamp,
    'time_str' => $dateStr,
    'ip_address' => $ip  // Store IP address
];

file_put_contents($dataFile, json_encode($readings, JSON_PRETTY_PRINT | JSON_NUMERIC_CHECK), LOCK_EX);

// Update history
$history = [];
if (file_exists($historyFile)) {
    $content = file_get_contents($historyFile);
    $history = json_decode($content, true);
    if (!is_array($history)) $history = [];
}

if (!isset($history[$device])) {
    $history[$device] = [];
}

$history[$device][] = [
    'voltage' => $voltage,
    'timestamp' => $timestamp,
    'time_str' => $dateStr,
    'ip_address' => $ip  // Store IP in history too
];

// Keep last 500 readings per device
if (count($history[$device]) > 500) {
    $history[$device] = array_slice($history[$device], -500);
}

file_put_contents($historyFile, json_encode($history, JSON_PRETTY_PRINT | JSON_NUMERIC_CHECK), LOCK_EX);

// Send response
header('Content-Type: application/json');
echo json_encode([
    'status' => 'success', 
    'device' => $device,
    'voltage' => $voltage,
    'timestamp' => $timestamp,
    'ip' => $ip
]);
?>
