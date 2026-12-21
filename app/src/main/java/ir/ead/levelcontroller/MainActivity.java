package ir.ead.levelcontroller;

import android.Manifest;
import android.annotation.SuppressLint;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.BluetoothProfile;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanResult;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.webkit.JavascriptInterface;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;

import androidx.annotation.NonNull;
import androidx.appcompat.app.AppCompatActivity;
import androidx.core.app.ActivityCompat;
import androidx.core.content.ContextCompat;

import org.json.JSONArray;
import org.json.JSONObject;

import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.UUID;

public class MainActivity extends AppCompatActivity {

    private static final int REQ_PERMS = 1001;
    private static final int TARGET_MTU = 247;
    private static final UUID NUS_SERVICE = UUID.fromString("6e400001-b5a3-f393-e0a9-e50e24dcca9e");
    private static final UUID NUS_RX_CHAR = UUID.fromString("6e400002-b5a3-f393-e0a9-e50e24dcca9e");
    private static final UUID NUS_TX_CHAR = UUID.fromString("6e400003-b5a3-f393-e0a9-e50e24dcca9e");
    private static final UUID CCCD_UUID   = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private WebView webView;
    private BluetoothAdapter btAdapter;
    private BluetoothLeScanner leScanner;
    private BluetoothGatt btGatt;
    private BluetoothGattCharacteristic rxChar;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final Map<String, BluetoothDevice> foundDevices = new HashMap<>();
    private final Map<String, Integer> foundRssi = new HashMap<>();
    private final Runnable rssiPoller = new Runnable() {
        @SuppressLint("MissingPermission")
        @Override
        public void run() {
            if (btGatt != null && servicesStarted) {
                try { btGatt.readRemoteRssi(); } catch (Exception ignored) {}
                mainHandler.postDelayed(this, 2000);
            }
        }
    };
    private boolean scanning = false;
    private boolean autoConnectPending = false;
    private boolean servicesStarted = false;
    private String connectedName = "";
    private String connectedAddr = "";

    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);

        webView = new WebView(this);
        WebSettings ws = webView.getSettings();
        ws.setJavaScriptEnabled(true);
        ws.setDomStorageEnabled(true);
        ws.setAllowFileAccess(true);

        webView.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageFinished(WebView view, String url) {
                super.onPageFinished(view, url);
                if (hasBlePermissions()) {
                    mainHandler.postDelayed(() -> {
                        autoConnectPending = true;
                        new BleBridge().startScan();
                    }, 450);
                }
            }
        });
        webView.addJavascriptInterface(new BleBridge(), "AndroidBLE");
        webView.loadUrl("file:///android_asset/index.html");
        setContentView(webView);

        BluetoothManager bm = (BluetoothManager) getSystemService(Context.BLUETOOTH_SERVICE);
        if (bm != null) btAdapter = bm.getAdapter();

        ensurePermissions();
    }

    private boolean hasBlePermissions() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            return ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_SCAN) == PackageManager.PERMISSION_GRANTED
                    && ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) == PackageManager.PERMISSION_GRANTED;
        }
        return ContextCompat.checkSelfPermission(this, Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED;
    }

    private void ensurePermissions() {
        List<String> req = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_SCAN) != PackageManager.PERMISSION_GRANTED)
                req.add(Manifest.permission.BLUETOOTH_SCAN);
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED)
                req.add(Manifest.permission.BLUETOOTH_CONNECT);
        } else {
            if (ContextCompat.checkSelfPermission(this, Manifest.permission.ACCESS_FINE_LOCATION) != PackageManager.PERMISSION_GRANTED)
                req.add(Manifest.permission.ACCESS_FINE_LOCATION);
        }
        if (!req.isEmpty()) {
            ActivityCompat.requestPermissions(this, req.toArray(new String[0]), REQ_PERMS);
        }
    }

    @Override
    public void onRequestPermissionsResult(int requestCode, @NonNull String[] permissions, @NonNull int[] grantResults) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults);
        if (requestCode == REQ_PERMS && hasBlePermissions()) {
            sendJs("onLog", "BLE permissions granted -> auto-scanning...");
            autoConnectPending = true;
            new BleBridge().startScan();
        }
    }

    private void sendJs(String fn, String arg) {
        String safe = JSONObject.quote(arg == null ? "" : arg);
        mainHandler.post(() -> {
            if (webView != null) {
                webView.evaluateJavascript(
                        "if(window.WaterTankBridge && window.WaterTankBridge." + fn + "){window.WaterTankBridge." + fn + "(" + safe + ");}",
                        null
                );
            }
        });
    }

    private void pushDeviceList() {
        try {
            JSONArray arr = new JSONArray();
            for (Map.Entry<String, BluetoothDevice> e : foundDevices.entrySet()) {
                JSONObject o = new JSONObject();
                o.put("address", e.getKey());
                @SuppressLint("MissingPermission")
                String n = e.getValue().getName();
                o.put("name", (n == null || n.isEmpty()) ? "Unknown BLE" : n);
                Integer rv = foundRssi.get(e.getKey());
                o.put("rssi", rv == null ? -999 : rv);
                arr.put(o);
            }
            sendJs("onDevices", arr.toString());
        } catch (Exception ignored) {}
    }

    private final ScanCallback scanCallback = new ScanCallback() {
        @SuppressLint("MissingPermission")
        @Override
        public void onScanResult(int callbackType, ScanResult result) {
            BluetoothDevice d = result.getDevice();
            if (d == null) return;
            String addr = d.getAddress();
            String name = d.getName();
            if (name != null && !name.isEmpty()) {
                boolean isTarget = name.toLowerCase().contains("watertank");
                if (isTarget || !foundDevices.containsKey(addr)) {
                    foundDevices.put(addr, d);
                    foundRssi.put(addr, result.getRssi());
                    pushDeviceList();
                    if (isTarget && autoConnectPending && btGatt == null) {
                        autoConnectPending = false;
                        sendJs("onLog", "Auto-connecting to " + name + "...");
                        new BleBridge().connect(addr);
                    }
                }
            }
        }

        @Override
        public void onScanFailed(int errorCode) {
            scanning = false;
            sendJs("onLog", "BLE Scan failed: " + errorCode);
        }
    };

    private final BluetoothGattCallback gattCallback = new BluetoothGattCallback() {
        @SuppressLint("MissingPermission")
        @Override
        public void onConnectionStateChange(BluetoothGatt gatt, int status, int newState) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                servicesStarted = false;
                sendJs("onLog", "Connected! Requesting MTU " + TARGET_MTU + "...");
                boolean requested = false;
                try {
                    requested = gatt.requestMtu(TARGET_MTU);
                } catch (Exception ignored) {}
                if (!requested) {
                    servicesStarted = true;
                    gatt.discoverServices();
                } else {
                    // Safety fallback if onMtuChanged is delayed
                    mainHandler.postDelayed(() -> {
                        if (!servicesStarted && btGatt == gatt) {
                            servicesStarted = true;
                            gatt.discoverServices();
                        }
                    }, 900);
                }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                rxChar = null;
                connectedName = "";
                connectedAddr = "";
                servicesStarted = false;
                mainHandler.removeCallbacks(rssiPoller);
                sendJs("onConnection", "disconnected||");
                sendJs("onLog", "BLE disconnected (status=" + status + ")");
                try { gatt.close(); } catch (Exception ignored) {}
                btGatt = null;
            }
        }

        @SuppressLint("MissingPermission")
        @Override
        public void onMtuChanged(BluetoothGatt gatt, int mtu, int status) {
            sendJs("onLog", "MTU negotiated: " + mtu + " (status=" + status + ")");
            if (!servicesStarted) {
                servicesStarted = true;
                gatt.discoverServices();
            }
        }

        @SuppressLint("MissingPermission")
        @Override
        public void onServicesDiscovered(BluetoothGatt gatt, int status) {
            if (status != BluetoothGatt.GATT_SUCCESS) {
                sendJs("onLog", "Service discovery failed: " + status);
                return;
            }
            BluetoothGattService svc = gatt.getService(NUS_SERVICE);
            if (svc == null) {
                sendJs("onLog", "NUS service not found on device!");
                return;
            }
            rxChar = svc.getCharacteristic(NUS_RX_CHAR);
            BluetoothGattCharacteristic txChar = svc.getCharacteristic(NUS_TX_CHAR);
            if (txChar != null) {
                gatt.setCharacteristicNotification(txChar, true);
                BluetoothGattDescriptor desc = txChar.getDescriptor(CCCD_UUID);
                if (desc != null) {
                    desc.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE);
                    gatt.writeDescriptor(desc);
                }
            }
            sendJs("onConnection", "connected|" + connectedName + "|" + connectedAddr);
            sendJs("onLog", "Ready! Connected to " + connectedName);
            mainHandler.postDelayed(() -> new BleBridge().sendCommand("{\"cmd\":\"status\"}\n"), 450);
            mainHandler.removeCallbacks(rssiPoller);
            mainHandler.postDelayed(rssiPoller, 1200);
        }

        @Override
        public void onCharacteristicChanged(BluetoothGatt gatt, BluetoothGattCharacteristic characteristic) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) return;
            byte[] data = characteristic.getValue();
            if (data != null && data.length > 0) {
                String msg = new String(data, StandardCharsets.UTF_8);
                sendJs("onTelemetryChunk", msg);
            }
        }

        @Override
        public void onCharacteristicChanged(@NonNull BluetoothGatt gatt,
                                            @NonNull BluetoothGattCharacteristic characteristic,
                                            @NonNull byte[] value) {
            String msg = new String(value, StandardCharsets.UTF_8);
            sendJs("onTelemetryChunk", msg);
        }

        @Override
        public void onReadRemoteRssi(BluetoothGatt gatt, int rssi, int status) {
            if (status == BluetoothGatt.GATT_SUCCESS) {
                sendJs("onBleRssi", String.valueOf(rssi));
            }
        }
    };

    public class BleBridge {
        @SuppressLint("MissingPermission")
        @JavascriptInterface
        public void startScan() {
            if (!hasBlePermissions()) {
                ensurePermissions();
                sendJs("onLog", "Please grant Bluetooth permissions.");
                return;
            }
            if (btAdapter == null || !btAdapter.isEnabled()) {
                sendJs("onLog", "Bluetooth is OFF. Turn on Bluetooth.");
                return;
            }
            foundDevices.clear();
            foundRssi.clear();
            pushDeviceList();
            leScanner = btAdapter.getBluetoothLeScanner();
            if (leScanner == null) {
                sendJs("onLog", "BLE Scanner unavailable.");
                return;
            }
            if (scanning) {
                try { leScanner.stopScan(scanCallback); } catch (Exception ignored) {}
            }
            scanning = true;
            sendJs("onLog", "Scanning for WaterTank boards...");
            leScanner.startScan(scanCallback);
            mainHandler.postDelayed(() -> {
                if (scanning) {
                    scanning = false;
                    try { leScanner.stopScan(scanCallback); } catch (Exception ignored) {}
                    sendJs("onLog", "Scan done. Found: " + foundDevices.size());
                }
            }, 9000);
        }

        @SuppressLint("MissingPermission")
        @JavascriptInterface
        public void connect(String address) {
            if (!hasBlePermissions()) { ensurePermissions(); return; }
            if (scanning && leScanner != null) {
                scanning = false;
                try { leScanner.stopScan(scanCallback); } catch (Exception ignored) {}
            }
            BluetoothDevice dev = foundDevices.get(address);
            if (dev == null && btAdapter != null) {
                try { dev = btAdapter.getRemoteDevice(address); } catch (Exception ignored) {}
            }
            if (dev == null) {
                sendJs("onLog", "Device not found: " + address);
                return;
            }
            if (btGatt != null) {
                try { btGatt.disconnect(); btGatt.close(); } catch (Exception ignored) {}
                btGatt = null;
            }
            String nm = dev.getName();
            connectedName = (nm == null || nm.isEmpty()) ? address : nm;
            connectedAddr = address;
            sendJs("onLog", "Connecting to " + connectedName + "...");
            btGatt = dev.connectGatt(MainActivity.this, false, gattCallback, BluetoothDevice.TRANSPORT_LE);
        }

        @SuppressLint("MissingPermission")
        @JavascriptInterface
        public void disconnect() {
            autoConnectPending = false;
            if (btGatt != null) {
                try { btGatt.disconnect(); } catch (Exception ignored) {}
            }
        }

        @SuppressLint("MissingPermission")
        @JavascriptInterface
        public boolean sendCommand(String json) {
            if (btGatt == null || rxChar == null) {
                sendJs("onLog", "Not connected to BLE device.");
                return false;
            }
            try {
                byte[] bytes = json.getBytes(StandardCharsets.UTF_8);
                rxChar.setWriteType(BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    int rc = btGatt.writeCharacteristic(rxChar, bytes, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
                    return rc == 0;
                } else {
                    rxChar.setValue(bytes);
                    return btGatt.writeCharacteristic(rxChar);
                }
            } catch (Exception e) {
                sendJs("onLog", "Write error: " + e.getMessage());
                return false;
            }
        }
    }

    @SuppressLint("MissingPermission")
    @Override
    protected void onDestroy() {
        mainHandler.removeCallbacks(rssiPoller);
        if (btGatt != null) {
            try { btGatt.disconnect(); btGatt.close(); } catch (Exception ignored) {}
        }
        super.onDestroy();
    }
}
