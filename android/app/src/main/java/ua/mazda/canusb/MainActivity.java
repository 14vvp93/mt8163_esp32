package ua.mazda.canusb;
import android.app.*;
import android.bluetooth.*;
import android.os.*;
import android.content.*;
import android.hardware.usb.*;
import android.widget.*;
import android.view.*;
import java.io.*;
import java.nio.charset.StandardCharsets;
import java.time.Instant;
import java.util.*;
import java.util.concurrent.ConcurrentLinkedQueue;

public class MainActivity extends Activity {
 final String PERM="ua.mazda.canusb.PERMISSION";
 UsbManager manager; UsbDevice device; UsbDeviceConnection connection;
 UsbInterface iface; UsbEndpoint in,out;
 volatile BluetoothSocket bt; volatile boolean bluetooth=false; volatile boolean running; Thread worker;
 final ConcurrentLinkedQueue<String> commands=new ConcurrentLinkedQueue<>();
 TextView status, recent; EditText note; Spinner rate;
 final Handler ui=new Handler(Looper.getMainLooper());
 volatile String summary="Disconnected", latest=""; volatile long lastStatus=0, frames=0;
 volatile File file; PowerManager.WakeLock wake;
 final BroadcastReceiver receiver=new BroadcastReceiver(){
 public void onReceive(Context c,Intent i){
 if(PERM.equals(i.getAction()) && i.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED,false)) open();
 if(UsbManager.ACTION_USB_DEVICE_DETACHED.equals(i.getAction()) && device!=null && device.equals(i.getParcelableExtra(UsbManager.EXTRA_DEVICE))) disconnect();
 }};
 @Override public void onCreate(Bundle b){super.onCreate(b);
 manager=(UsbManager)getSystemService(USB_SERVICE);
 IntentFilter f=new IntentFilter(PERM); f.addAction(UsbManager.ACTION_USB_DEVICE_DETACHED); registerReceiver(receiver,f);
 LinearLayout l=new LinearLayout(this); l.setOrientation(1); l.setPadding(24,24,24,24); setContentView(l);
 status=new TextView(this); l.addView(status);
 button(l,"Connect USB",v->connect()); button(l,"Connect vLinker Bluetooth",v->connectBt()); button(l,"Disconnect",v->disconnect());
 rate=new Spinner(this); rate.setAdapter(new ArrayAdapter<String>(this,android.R.layout.simple_spinner_dropdown_item,new String[]{"125","500"})); l.addView(rate);
 button(l,"Start CAN",v->send("START "+rate.getSelectedItem())); button(l,"Stop CAN",v->send("STOP"));
 note=new EditText(this); note.setHint("Test marker"); l.addView(note);
 button(l,"Mark",v->{String n=note.getText().toString().replaceAll("[\\r\\n,]"," "); send("MARK "+(SystemClock.elapsedRealtime()&0xffffffffL)); marker=n;});
 button(l,"Export CSV",v->{if(running||worker!=null){summary="Disconnect before export";return;} if(file!=null){Intent i=new Intent(Intent.ACTION_CREATE_DOCUMENT);i.setType("text/csv");i.putExtra(Intent.EXTRA_TITLE,file.getName());startActivityForResult(i,7);}});
 recent=new TextView(this); recent.setTextIsSelectable(true); ScrollView scroll=new ScrollView(this);scroll.addView(recent);l.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
 ui.post(tick);
 }
 volatile String marker="";
 final Runnable tick=new Runnable(){public void run(){status.setText(summary+"\nFrames: "+frames+(running && !bluetooth && SystemClock.elapsedRealtime()-lastStatus>3000?" | STATUS TIMEOUT":""));recent.setText(latest);ui.postDelayed(this,250);}};
 void button(LinearLayout l,String s,View.OnClickListener a){Button b=new Button(this);b.setText(s);b.setOnClickListener(a);l.addView(b);}
 void send(String s){if(running)commands.add(s);}
 void connectBt(){
 if(worker!=null)return;
 if(Build.VERSION.SDK_INT>=31 && checkSelfPermission("android.permission.BLUETOOTH_CONNECT")!=0){requestPermissions(new String[]{"android.permission.BLUETOOTH_CONNECT"},8);return;}
 BluetoothAdapter a=BluetoothAdapter.getDefaultAdapter();if(a==null||!a.isEnabled()){summary="Enable Bluetooth";return;}
 ArrayList<BluetoothDevice> ds=new ArrayList<>(a.getBondedDevices());String[] names=new String[ds.size()];for(int i=0;i<names.length;i++)names[i]=ds.get(i).getName();
 if(ds.isEmpty()){summary="Pair vLinker FD in Android settings";return;}
 new AlertDialog.Builder(this).setTitle("Select paired vLinker FD").setItems(names,(d,i)->{
 bluetooth=true;running=true;frames=0;latest="";commands.clear();summary="Connecting Bluetooth";
 worker=new Thread(()->recordBt(ds.get(i)));worker.start();
 }).show();
 }
 @Override public void onRequestPermissionsResult(int r,String[] p,int[] g){super.onRequestPermissionsResult(r,p,g);if(r==8&&g.length>0&&g[0]==0)connectBt();}
 void btSend(String s)throws IOException{bt.getOutputStream().write((s+"\r").getBytes(StandardCharsets.US_ASCII));}
 String btPrompt(InputStream in)throws IOException{
 StringBuilder b=new StringBuilder();long end=SystemClock.elapsedRealtime()+4000;
 while(running&&SystemClock.elapsedRealtime()<end){if(in.available()==0){SystemClock.sleep(10);continue;}int c=in.read();if(c<0)throw new EOFException();if(c=='>')return b.toString();if(b.length()<8192)b.append((char)c);}
 throw new IOException("Adapter prompt timeout");
 }
 void btConfig(InputStream in,String cmd)throws IOException{btSend(cmd);String reply=btPrompt(in);if(!reply.toUpperCase(Locale.US).contains("OK"))throw new IOException(cmd+": "+reply.trim());}
 void recordBt(BluetoothDevice d){
 try{bt=d.createRfcommSocketToServiceRecord(UUID.fromString("00001101-0000-1000-8000-00805F9B34FB"));bt.connect();InputStream in=bt.getInputStream();
 file=new File(getFilesDir(),"vlinker-"+System.currentTimeMillis()+".csv");
 try(BufferedWriter w=new BufferedWriter(new FileWriter(file),32768)){
 w.write("kind,host_utc,device_us,sequence,rate_kbps,id_hex,extended,rtr,dlc,data_hex,usb_dropped,rx_missed,rx_overrun,bus_errors,driver_error,queue_depth,note\n");
 btSend("");btPrompt(in);btConfig(in,"ATE0");btConfig(in,"ATL0");btConfig(in,"ATS1");btConfig(in,"ATH1");btConfig(in,"ATCAF0");btConfig(in,"ATCSM1");
 summary="vLinker connected";boolean monitoring=false;int kb=125;StringBuilder line=new StringBuilder();long flush=0;
 while(running){String cmd=commands.poll();
 if(cmd!=null){
 if(cmd.startsWith("MARK ")){w.write("marker,"+Instant.now()+",,,,,,,,,,,,,,,"+marker.replace("\"","'")+"\n");}
 else {if(monitoring){btSend("");btPrompt(in);monitoring=false;line.setLength(0);}
 if(cmd.startsWith("START ")){kb=Integer.parseInt(cmd.substring(6));btConfig(in,kb==125?"STP 53":"STP 33");btConfig(in,"ATCSM1");btSend("ATMA");monitoring=true;summary="Monitoring "+kb+" kbps";}else summary="Stopped";}
 }
 while(in.available()>0){int c=in.read();if(c<0)throw new EOFException();if(c=='>'){monitoring=false;summary="Monitor stopped: "+line;line.setLength(0);}else if(c==13||c==10){String v=line.toString().trim();line.setLength(0);if(!v.isEmpty())btFrame(v,kb,w);}else if(line.length()<256)line.append((char)c);}
 long now=SystemClock.elapsedRealtime();if(now-flush>1000){w.flush();flush=now;}SystemClock.sleep(5);
 }
 }
 }catch(Exception e){if(running)summary="Bluetooth error: "+e.getMessage();}finally{running=false;try{if(bt!=null)bt.close();}catch(IOException ignored){}bt=null;ui.post(()->{worker=null;if(!summary.contains("error"))summary="Disconnected; CSV saved";});}
 }
 void btFrame(String v,int kb,BufferedWriter w)throws IOException{
 String[] p=v.split("\\s+");String id=p[0];int offset=1;
 if(p.length>=4&&p[0].length()==2&&p[1].length()==2&&p[2].length()==2&&p[3].length()==2){id=p[0]+p[1]+p[2]+p[3];offset=4;}
 if(!id.matches("[0-9A-Fa-f]{3}|[0-9A-Fa-f]{8}")){summary="Adapter: "+v;w.write("diagnostic,"+Instant.now()+",,,,,,,,,,,,,,,"+v.replace(',',' ').replace('"',' ')+"\n");return;}
 StringBuilder data=new StringBuilder();for(int i=offset;i<p.length;i++){if(!p[i].matches("[0-9A-Fa-f]{2}"))return;data.append(p[i]);}
 if(data.length()>16)return;frames++;latest=id+"  "+data+"\n"+latest;if(latest.length()>3000)latest=latest.substring(0,3000);
 String[] row=new String[17];Arrays.fill(row,"");row[0]="frame";row[1]=Instant.now().toString();row[3]=""+frames;row[4]=""+kb;row[5]=id.toUpperCase(Locale.US);row[6]=id.length()==8?"1":"0";row[7]="0";row[8]=""+data.length()/2;row[9]=data.toString();w.write(String.join(",",row));w.newLine();
 }
 void connect(){if(worker!=null)return; bluetooth=false; device=null;
 for(UsbDevice d:manager.getDeviceList().values())if(d.getVendorId()==0x303a && d.getProductId()==0x1001){device=d;break;}
 if(device==null){summary="ESP32-S3 USB Serial/JTAG not found";return;}
 if(manager.hasPermission(device))open();else manager.requestPermission(device,PendingIntent.getBroadcast(this,0,new Intent(PERM).setPackage(getPackageName()),PendingIntent.FLAG_MUTABLE));
 }
 void open(){if(worker!=null||device==null)return; iface=null;in=null;out=null;
 for(int k=0;k<device.getInterfaceCount();k++){UsbInterface x=device.getInterface(k);UsbEndpoint a=null,b=null;
 for(int j=0;j<x.getEndpointCount();j++){UsbEndpoint e=x.getEndpoint(j);if(e.getType()==UsbConstants.USB_ENDPOINT_XFER_BULK){if(e.getDirection()==UsbConstants.USB_DIR_IN)a=e;else b=e;}}
 if(a!=null&&b!=null&&x.getInterfaceClass()==10){iface=x;in=a;out=b;break;}}
 if(iface==null){summary="CDC data interface missing";return;}
 connection=manager.openDevice(device);if(connection==null||!connection.claimInterface(iface,true)){if(connection!=null)connection.close();summary="USB claim failed";return;}
 for(int k=0;k<device.getInterfaceCount();k++){UsbInterface x=device.getInterface(k);if(x.getInterfaceClass()==2){connection.controlTransfer(0x21,0x22,3,x.getId(),null,0,500);break;}}
 commands.clear();frames=0;latest="";lastStatus=SystemClock.elapsedRealtime();running=true;
 wake=((PowerManager)getSystemService(POWER_SERVICE)).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK,"MazdaCAN:USB");wake.acquire();
 worker=new Thread(this::record);worker.start();
 }
 void write(String s)throws IOException{byte[] b=(s+"\n").getBytes(StandardCharsets.US_ASCII);if(connection.bulkTransfer(out,b,b.length,500)!=b.length)throw new IOException("USB write failed");}
 void record(){try{
 file=new File(getFilesDir(),"mazda-"+System.currentTimeMillis()+".csv");
 try(BufferedWriter w=new BufferedWriter(new FileWriter(file),32768)){
 w.write("kind,host_utc,device_us,sequence,rate_kbps,id_hex,extended,rtr,dlc,data_hex,usb_dropped,rx_missed,rx_overrun,bus_errors,driver_error,queue_depth,note\n");
 write("LOG");summary="Connected";byte[] buf=new byte[4096];StringBuilder line=new StringBuilder();boolean discard=false;long flush=0;
 while(running){String cmd;while((cmd=commands.poll())!=null)write(cmd);
 int n=connection.bulkTransfer(in,buf,buf.length,100);
 for(int i=0;i<n;i++){char c=(char)(buf[i]&255);if(c=='\n'){if(!discard)parse(line.toString().trim(),w);line.setLength(0);discard=false;}else if(line.length()<256&&!discard)line.append(c);else discard=true;}
 long now=SystemClock.elapsedRealtime();if(now-flush>1000){w.flush();flush=now;}
 }
 try{write("STOP");write("END");}catch(IOException ignored){}
 }
 }catch(Exception e){summary="Error: "+e.getMessage();}finally{running=false;connection.releaseInterface(iface);connection.close();if(wake!=null&&wake.isHeld())wake.release();ui.post(()->{worker=null;if(!summary.startsWith("Error"))summary="Disconnected; CSV saved";});}}
 void parse(String s,BufferedWriter w)throws IOException{
 String[] p=s.split(",",-1),r=new String[17];Arrays.fill(r,"");r[1]=Instant.now().toString();
 try{if(p.length==8&&p[0].equals("F")){int flags=Integer.parseInt(p[5]);int dlc=Integer.parseInt(p[6]);if(flags<0||flags>3||dlc<0||dlc>8||!p[4].matches("[0-9A-F]{1,8}")||!p[7].matches("[0-9A-F]*")||p[7].length()!=((flags&2)!=0?0:dlc*2))return;
 r[0]="frame";r[2]=p[1];r[3]=p[2];r[4]=p[3];r[5]=p[4];r[6]=""+(flags&1);r[7]=""+((flags>>1)&1);r[8]=p[6];r[9]=p[7];frames++;latest=(p[4]+"  "+p[7]+"\n"+latest);if(latest.length()>3000)latest=latest.substring(0,3000);
 }else if(p.length==10&&p[0].equals("S")){r[0]="status";r[2]=p[1];r[3]=p[2];r[4]=p[3];System.arraycopy(p,4,r,10,6);lastStatus=SystemClock.elapsedRealtime();summary="CAN "+p[3]+" kbps | errors "+p[7]+" | dropped "+p[4]+" | missed "+p[5]+" | overrun "+p[6];
 }else if(p.length==6&&p[0].equals("D")){r[0]="diagnostic";r[2]=p[1];r[16]="REC="+p[2]+" TEC="+p[3]+" edges="+p[4]+" RX="+p[5];
 }else if(p.length==6&&p[0].equals("R")){r[0]="diagnostic";r[2]=p[1];r[16]="samples="+p[2]+" 2us="+p[3]+" 8us="+p[4]+" short="+p[5];
 }else if(p.length==3&&p[0].equals("M")){r[0]="marker";r[2]=p[1];r[16]=marker.replace("\"","'");}else return;
 w.write(String.join(",",r));w.newLine();}catch(NumberFormatException ignored){}
 }
 void disconnect(){running=false; if(bt!=null)try{bt.close();}catch(IOException ignored){}}
 @Override protected void onActivityResult(int req,int res,Intent data){super.onActivityResult(req,res,data);if(req==7&&res==RESULT_OK&&data!=null&&file!=null){try(InputStream i=new FileInputStream(file);OutputStream o=getContentResolver().openOutputStream(data.getData())){byte[] b=new byte[8192];int n;while((n=i.read(b))!=-1)o.write(b,0,n);summary="CSV exported";}catch(Exception e){summary="Export failed: "+e.getMessage();}}}
 @Override protected void onDestroy(){disconnect();ui.removeCallbacks(tick);unregisterReceiver(receiver);super.onDestroy();}
}
