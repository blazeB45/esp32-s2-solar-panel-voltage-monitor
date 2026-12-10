<?php
header('Content-Type: text/csv');
header('Content-Disposition: attachment; filename="pv_readings.csv"');

$historyFile = '/var/www/pv-monitor/data/history.json';
$device = isset($_GET['device']) ? $_GET['device'] : null;

if (file_exists($historyFile)) {
    $history = json_decode(file_get_contents($historyFile), true);
    
    // Create output stream
    $output = fopen('php://output', 'w');
    
    // Add headers
    fputcsv($output, ['Device', 'Timestamp', 'Date', 'Voltage (V)']);
    
    foreach ($history as $deviceName => $readings) {
        if ($device && $device !== $deviceName) continue;
        
        foreach ($readings as $reading) {
            fputcsv($output, [
                $deviceName,
                $reading['timestamp'],
                $reading['time_str'],
                $reading['voltage']
            ]);
        }
    }
    
    fclose($output);
}
?>
