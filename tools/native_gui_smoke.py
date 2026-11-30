"""Linux GUI acceptance check on an isolated X display.
Start Xvfb :198 -screen 0 1280x800x24 -nolisten tcp first.
Needs libX11, libXtst, xwininfo and ImageMagick import.
Usage: python3 tools/native_gui_smoke.py path/to/escapade_demo /tmp/esc-ui
"""
import ctypes as C,os,pathlib,re,socket,subprocess,threading,time,sys
out=pathlib.Path(sys.argv[2]);out.mkdir(parents=True,exist_ok=True)
display=os.environ.get('ESC_QA_DISPLAY',':198')
server=socket.socket();server.bind(('127.0.0.1',0));server.listen();received=bytearray();stop=threading.Event()
def peer():
 c,_=server.accept();c.settimeout(.2)
 c.sendall(b'\r\nESCapade native GUI\r\ncopy\r\n\x1b[1mBold\x1b[0m \x1b[3mItalic\x1b[0m\r\nCombining e\xcc\x81\r\n')
 while not stop.is_set():
  try:
   b=c.recv(8192)
   if not b:break
   received.extend(b)
  except socket.timeout:pass
 c.close()
threading.Thread(target=peer,daemon=True).start()
env=dict(os.environ,DISPLAY=display,LIBGL_ALWAYS_SOFTWARE='1',__GLX_VENDOR_LIBRARY_NAME='mesa')
log=(out/'native-gui.log').open('w');app=subprocess.Popen([sys.argv[1],'--connect',f'tcp://127.0.0.1:{server.getsockname()[1]}'],env=env,stdout=log,stderr=log)
try:
 deadline=time.time()+20;window=None
 while time.time()<deadline:
  output=subprocess.check_output(['xwininfo','-root','-tree'],env=env,text=True)
  found=re.search(r'(0x[0-9a-f]+) "ESCapade Demo"',output)
  if found:window=int(found[1],16);break
  time.sleep(.1)
 assert window,'GLFW window not created'
 x=C.CDLL('libX11.so.6');xt=C.CDLL('libXtst.so.6');x.XOpenDisplay.restype=C.c_void_p
 d=x.XOpenDisplay(display.encode());assert d
 x.XSetInputFocus.argtypes=[C.c_void_p,C.c_ulong,C.c_int,C.c_ulong];x.XFlush.argtypes=[C.c_void_p]
 x.XKeysymToKeycode.argtypes=[C.c_void_p,C.c_ulong];x.XKeysymToKeycode.restype=C.c_uint
 xt.XTestFakeKeyEvent.argtypes=[C.c_void_p,C.c_uint,C.c_int,C.c_ulong]
 xt.XTestFakeButtonEvent.argtypes=[C.c_void_p,C.c_uint,C.c_int,C.c_ulong]
 xt.XTestFakeMotionEvent.argtypes=[C.c_void_p,C.c_int,C.c_int,C.c_int,C.c_ulong]
 def key(sym,down):xt.XTestFakeKeyEvent(d,x.XKeysymToKeycode(d,sym),down,0);x.XFlush(d)
 def move(a,b):xt.XTestFakeMotionEvent(d,-1,a,b,0);x.XFlush(d)
 def button(down):xt.XTestFakeButtonEvent(d,1,down,0);x.XFlush(d)
 x.XSetInputFocus(d,window,1,0);time.sleep(1)
 key(ord('q'),1);key(ord('q'),0);time.sleep(.2);assert b'q' in received,'keyboard did not reach TELNET peer'
 # Cell width is 9 px at the embedded face's 14 px size. Drag over row 2.
 move(2,38);button(1);time.sleep(.1);move(29,38);time.sleep(.1);button(0);time.sleep(.2)
 for sym in (0xffe3,0xffe1):key(sym,1)
 key(ord('c'),1);key(ord('c'),0)
 for sym in (0xffe1,0xffe3):key(sym,0)
 time.sleep(.2)
 for sym in (0xffe3,0xffe1):key(sym,1)
 key(ord('v'),1);key(ord('v'),0)
 for sym in (0xffe1,0xffe3):key(sym,0)
 time.sleep(.3)
 (out/'native-gui-wire.bin').write_bytes(received)
 assert b'copy' in received,repr(bytes(received))
 x.XResizeWindow.argtypes=[C.c_void_p,C.c_ulong,C.c_uint,C.c_uint];x.XResizeWindow(d,window,900,600);x.XFlush(d);time.sleep(.5)
 subprocess.run(['import','-window',hex(window),str(out/'native-gui.png')],env=env,check=True)
 # WM_DELETE_WINDOW delivers a normal close request, exercising orderly teardown.
 class Client(C.Structure):
  _fields_=[('type',C.c_int),('serial',C.c_ulong),('send_event',C.c_int),('display',C.c_void_p),('window',C.c_ulong),('message_type',C.c_ulong),('format',C.c_int),('data',C.c_long*5)]
 class Event(C.Union):_fields_=[('client',Client),('pad',C.c_long*24)]
 x.XInternAtom.argtypes=[C.c_void_p,C.c_char_p,C.c_int];x.XInternAtom.restype=C.c_ulong
 event=Event();event.client.type=33;event.client.window=window;event.client.message_type=x.XInternAtom(d,b'WM_PROTOCOLS',0);event.client.format=32;event.client.data[0]=x.XInternAtom(d,b'WM_DELETE_WINDOW',0)
 x.XSendEvent.argtypes=[C.c_void_p,C.c_ulong,C.c_int,C.c_long,C.c_void_p];x.XSendEvent(d,window,0,0,C.byref(event));x.XFlush(d)
 assert app.wait(timeout=10)==0
 print('PASS: actual GLFW/ImGui window, keyboard to TCP peer, mouse drag, clipboard copy/paste, resize, normal close')
finally:
 stop.set();server.close()
 if app.poll() is None:app.terminate();app.wait(timeout=10)
 log.close()
