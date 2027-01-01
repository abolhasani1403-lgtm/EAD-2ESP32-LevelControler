package ir.ead.lab;
import android.app.Activity;
import android.os.*;
import android.bluetooth.*;
import android.bluetooth.le.*;
import android.webkit.*;
import java.util.*;
import org.json.JSONObject;
public class Main extends Activity {
 final Handler h=new Handler(Looper.getMainLooper());
 final UUID service=UUID.fromString("cac34800-88fa-4070-80c2-032edbd55a48"), value=UUID.fromString("cac34801-88fa-4070-80c2-032edbd55a48");
 WebView web; BluetoothGatt g; ScanCallback scan; BluetoothLeScanner scanner;
 final UUID service50=UUID.fromString("cac34800-88fa-4070-80c2-032edbd55a50"), value50=UUID.fromString("cac34801-88fa-4070-80c2-032edbd55a50");
 final UUID hil=UUID.fromString("cac34854-88fa-4070-80c2-032edbd55a48"), writeId=UUID.fromString("cac34855-88fa-4070-80c2-032edbd55a48");
 byte[] next;long deadline54;
 void poll54(BluetoothGatt b){if(b!=g)return;try{
  BluetoothGattService srv=b.getService(service);
  if(srv!=null && srv.getCharacteristic(hil)!=null){
   if(SystemClock.elapsedRealtime()>deadline54)next=null;
   if(next!=null){BluetoothGattCharacteristic c=srv.getCharacteristic(writeId);c.setValue(next);next=null;if(!b.writeCharacteristic(c))stop("خطای ارسال");return;}
   if(!b.readCharacteristic(srv.getCharacteristic(hil)))stop("خطای خواندن آزمایشگاه");return;
  }
  read(b);
 }catch(Exception e){stop("خطای آزمایشگاه");}}
 boolean active;
 void show(String s){web.evaluateJavascript("window.board48 && board48("+JSONObject.quote(s)+")",null);}
 void stop(String s){
  next=null;web.evaluateJavascript("window.reset54&&reset54()",null);
  h.removeCallbacksAndMessages(null);
  try{if(scan!=null)scanner.stopScan(scan);}catch(Exception ignored){} scan=null;
  try{if(g!=null)g.close();}catch(Exception ignored){} g=null; show(s);
 }
 final Runnable timeout=()->stop("داده تازه نرسید؛ اتصال مجدد را بزنید");
 void watch(){h.removeCallbacks(timeout);h.postDelayed(timeout,12000);}
 void start(){
  if(!active)return;
  String[] permissions=Build.VERSION.SDK_INT>=31?new String[]{"android.permission.BLUETOOTH_SCAN","android.permission.BLUETOOTH_CONNECT"}:new String[]{"android.permission.ACCESS_FINE_LOCATION"};
  for(String p:permissions)if(checkSelfPermission(p)!=0){requestPermissions(permissions,48);return;}
  stop("جست‌وجوی برد مخزن…");
  try{
   scanner=getSystemService(BluetoothManager.class).getAdapter().getBluetoothLeScanner();
   if(scanner==null){show("بلوتوث را روشن کنید");return;}
   scan=new ScanCallback(){
    public void onScanFailed(int code){if(scan==this)stop("خطای جست‌وجو: "+code);}
    public void onScanResult(int type,ScanResult r){if(scan!=this)return;
     stop("اتصال به مخزن…"); watch();
     try{g=r.getDevice().connectGatt(Main.this,false,events,BluetoothDevice.TRANSPORT_LE);}catch(Exception e){stop("خطای اتصال");}
    }
   };
   watch();scanner.startScan(Arrays.asList(new ScanFilter.Builder().setServiceUuid(new ParcelUuid(service)).build(),new ScanFilter.Builder().setServiceUuid(new ParcelUuid(service50)).build()),new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(),scan);
  }catch(Exception e){stop("مجوز و وضعیت بلوتوث را بررسی کنید");}
 }
 void read(BluetoothGatt b){if(b!=g)return;try{boolean legacy=b.getService(service)!=null;if(!b.readCharacteristic(b.getService(legacy?service:service50).getCharacteristic(legacy?value:value50)))stop("خواندن ناموفق");}catch(Exception e){stop("سرویس مخزن در دسترس نیست");}}
 final BluetoothGattCallback events=new BluetoothGattCallback(){
  public void onConnectionStateChange(BluetoothGatt b,int s,int state){h.post(()->{if(b!=g)return;
   try{if(s!=0||state!=2||!b.discoverServices())stop("ارتباط گوشی قطع شد");}catch(Exception e){stop("خطای بلوتوث");}});}
  public void onServicesDiscovered(BluetoothGatt b,int s){h.post(()->{if(b!=g)return;if(s==0)read(b);else stop("خطای شناسایی سرویس مخزن");});}
  public void onCharacteristicWrite(BluetoothGatt b,BluetoothGattCharacteristic c,int s){h.post(()->{if(b!=g)return;if(s!=0)stop("ارسال رد شد");else poll54(b);});}
  public void onCharacteristicRead(BluetoothGatt b,BluetoothGattCharacteristic c,int s){byte[] raw=c.getValue();String x=c.getStringValue(0);h.post(()->{
   if(b!=g)return;
   if(c.getUuid().equals(hil)){
    if(s==0 && raw!=null && raw.length==20){StringJoiner j=new StringJoiner(",");for(byte t:raw)j.add(Integer.toString(t&255));web.evaluateJavascript("window.state54&&state54(["+j+"])",null);}
    read(b);return;
   }
   if(c.getUuid().toString().startsWith("cac34853")){
    if(s==0 && raw!=null && raw.length==20){java.nio.ByteBuffer d=java.nio.ByteBuffer.wrap(raw).order(java.nio.ByteOrder.LITTLE_ENDIAN);
     web.evaluateJavascript("window.event53&&event53(["+(d.getInt()&0xffffffffL)+","+(d.getInt()&0xffffffffL)+","+(d.getInt()&0xffffffffL)+","+d.getShort()+","+d.getShort()+","+(d.getInt()&0xffffffffL)+"])",null);}
    h.postDelayed(()->poll54(b),320);return;
   }
   if(s!=0||x==null||!x.matches("[0-9]{1,5},[01],[0-9]{1,3},[01]")){stop("داده نامعتبر");return;}
   watch();show(x);
   try{BluetoothGattCharacteristic log=b.getService(service).getCharacteristic(UUID.fromString("cac34853-88fa-4070-80c2-032edbd55a48"));if(log!=null&&b.readCharacteristic(log))return;}catch(Exception ignored){}
   h.postDelayed(()->poll54(b),1200);
  });}
 };
 public void onRequestPermissionsResult(int id,String[] p,int[] results){super.onRequestPermissionsResult(id,p,results);if(id!=48)return;
  if(results.length==0)return;for(int v:results)if(v!=0){show("مجوز بلوتوث یا مکان لازم است");return;}start();}
 protected void onResume(){super.onResume();active=true;}
 protected void onStop(){active=false;stop("ارتباط گوشی متوقف شد");super.onStop();}
 protected void onCreate(Bundle state){super.onCreate(state);web=new WebView(this);
  web.getSettings().setJavaScriptEnabled(true);web.getSettings().setDomStorageEnabled(true);web.getSettings().setAllowFileAccess(false);
  web.setWebViewClient(new WebViewClient(){public boolean shouldOverrideUrlLoading(WebView v,WebResourceRequest r){return true;}});
  web.addJavascriptInterface(new Object(){@JavascriptInterface public void apply54(int tx,int i,int v){h.post(()->{if(g!=null && next==null && tx>0 && i>=0 && i<6 && v>=0 && v<=65535){deadline54=SystemClock.elapsedRealtime()+1500;next=java.nio.ByteBuffer.allocate(8).order(java.nio.ByteOrder.LITTLE_ENDIAN).putInt(tx).putShort((short)i).putShort((short)v).array();}});}
  @JavascriptInterface public void connect(){h.post(Main.this::start);}@JavascriptInterface public void disconnect(){h.post(()->stop("ارتباط گوشی قطع شد"));}},"Tank48");
  setContentView(web);web.loadUrl("file:///android_asset/index.html");}
}
