<?php
header('Content-Type: application/json');
header('Access-Control-Allow-Origin: *');

$dataFile = '/var/www/pv-monitor/data/latest_readings.json';

if (file_exists($dataFile)) {
    $readings = json_decode(file_get_contents($dataFile), true);
    if (!is_array($readings)) $readings = [];
    
    $voltages = [];
    foreach ($readings as $panel) {
        if (isset($panel['voltage']) && is_numeric($panel['voltage'])) {
            $voltages[] = $panel['voltage'];
        }
    }
    
    $avgVoltage = !empty($voltages) ? array_sum($voltages) / count($voltages) : 0;
    $minVoltage = !empty($voltages) ? min($voltages) : 0;
    $maxVoltage = !empty($voltages) ? max($voltages) : 0;
    
    $response = [
        'panels' => $readings,
        'summary' => [
            'avgVoltage' => round($avgVoltage, 2),
            'minVoltage' => round($minVoltage, 2),
            'maxVoltage' => round($maxVoltage, 2),
            'panelCount' => count($readings),
            'lastUpdate' => time()
        ]
    ];
    
    echo json_encode($response, JSON_NUMERIC_CHECK);
} else {
    echo json_encode([
        'panels' => [], 
        'summary' => [
            'avgVoltage' => 0, 
            'minVoltage' => 0, 
            'maxVoltage' => 0,
            'panelCount' => 0,
            'lastUpdate' => time()
        ]
    ]);
}
?>
