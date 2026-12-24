import sys,glob
from PIL import Image,ImageDraw
fs=sorted(glob.glob('/tmp/shots/*.ppm'))
if len(sys.argv)>2: fs=[f for f in fs if int(sys.argv[2])<=int(f[-9:-4])<=int(sys.argv[3])]
W=240;H=180;c=6;r=(len(fs)+c-1)//c
S=Image.new('RGB',(W*c,(H+12)*r))
d=ImageDraw.Draw(S)
for i,f in enumerate(fs):
    x,y=i%c*W,i//c*(H+12); S.paste(Image.open(f).resize((W,H)),(x,y)); d.text((x+2,y+H),f[-9:-4],fill=(255,255,0))
S.save(sys.argv[1])
