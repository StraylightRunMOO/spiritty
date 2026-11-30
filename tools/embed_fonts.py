from pathlib import Path
import sys
out=Path(sys.argv[2]);out.parent.mkdir(parents=True,exist_ok=True)
with out.open('w') as f:
 f.write('/* Generated from bundled OFL ObelMono 1.002; see assets/fonts/OFL.txt. */\n')
 for i,style in enumerate(['Regular','Bold','Italic','BoldItalic']):
  data=(Path(sys.argv[1])/('ObelMono-'+style+'.ttf')).read_bytes()
  f.write(f'static const unsigned char esc_font_data_{i}[] = {{\n')
  for k in range(0,len(data),32):f.write(','.join(map(str,data[k:k+32]))+',\n')
  f.write('};\n')
