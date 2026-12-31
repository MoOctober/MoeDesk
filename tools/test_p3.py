from pathlib import Path
import os,subprocess,tempfile,sys,shutil
os.chdir(Path(__file__).resolve().parents[1])
subprocess.run([sys.executable,'tools/test_p2.py'],check=True)
subprocess.run(['node','tests/test_lrc.js'],check=True)
subprocess.run(['node','--check','console/lyrics.js'],check=True)
with tempfile.TemporaryDirectory() as tmp:
 exe=str(Path(tmp)/'lyric')
 subprocess.run(['gcc','-std=c11','-Wall','-Imain','-Itests/host_stubs','tests/test_lyrics.c','main/pet_lyrics.c','-o',exe],check=True)
 subprocess.run([exe],check=True)
 print('Lyrics heartbeat/TTL, frame revisions, rotation OK',flush=True)
 if shutil.which('javac') and shutil.which('java'):
  j='android/app/src/main/java/com/moedesk/bridge/'
  subprocess.run(['javac','-encoding','UTF-8','-d',tmp,j+'Lrc.java',j+'Transport.java','tests/TestLrc.java'],check=True)
  subprocess.run(['java','-cp',tmp,'com.moedesk.bridge.TestLrc','tests/lrc.fixture'],check=True)
 else:print('SKIP: Java SDK unavailable')
