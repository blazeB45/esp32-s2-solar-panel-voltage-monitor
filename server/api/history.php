<?php
header('Content-Type: application/json');
header('Access-Control-Allow-Origin: *');

$historyFile = '/var/www/pv-monitor/data/history.json';
$selectedDevice = isset($_GET['device']) ? $_GET['device'] : null;
$hours = isset($_GET['hours']) ? intval($_GET['hours']) : 24;

if (!file_exists($historyFile)) {
    echo json_encode([]);
    exit;
}

$history = json_decode(file_get_contents($historyFile), true);
if (!is_array($history)) {
    echo json_encode([]);
    exit;
}

$cutoffTime = time() - ($hours * 3600);
$response = [];

foreach ($history as $device => $readings) {
    if ($selectedDevice && $selectedDevice !== 'all' && $selectedDevice !== $device) {
        continue;
    }
    
    if (!is_array($readings)) continue;
    
    $filtered = array_filter($readings, function($r) use ($cutoffTime) {
        return isset($r['timestamp']) && $r['timestamp'] >= $cutoffTime;
    });
    
    if (!empty($filtered)) {
        $response[$device] = array_values($filtered);
    }
}

echo json_encode($response, JSON_NUMERIC_CHECK);
?>
