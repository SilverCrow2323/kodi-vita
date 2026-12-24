# Icona, avvio e LiveArea con la grafica di Kodi/Estuary. Uso: art.py <kodi>
# Il simbolo e' il file originale del sorgente di Kodi (marchio della XBMC Foundation: solo per uso personale).
import re,sys
import numpy as np
from PIL import Image,ImageDraw,ImageFont
K=sys.argv[1];B='build '+str(int(re.search(r'APP_VER=00\.(\d+)',open('package.sh').read())[1]))
F=K+'/addons/skin.estuary/fonts/NotoSans-Regular.ttf';
# le istruzioni di hinting di questo file ingannano le FreeType recenti: si tolgono (Kodi non le usa)
import io
from fontTools.ttLib import TTFont
t=TTFont(F)
for k in('fpgm','prep','cvt '):del t[k]
for g in t['glyf'].glyphs.values():
    g.expand(t['glyf'])
    g.removeHinting()
T=io.BytesIO();t.save(T);f=lambda s:ImageFont.truetype(io.BytesIO(T.getvalue()),s)
icon=Image.open(K+'/media/icon256x256.png').convert('RGBA')
BLUE,WHITE,GREY=(18,160,199),(240,240,240),(160,176,182)
def sfondo(w,h):
    # stessa luce dello sfondo di Estuary, colorata con primary_background (0E597E)
    l=np.asarray(Image.open(K+'/addons/skin.estuary/extras/backgrounds/primary.jpg').convert('L').resize((w,h),Image.LANCZOS),float)/255
    a=l[...,None]**1.5*np.array([14,89,126])*.75+np.array([3,8,11]);a+=np.random.default_rng(1).uniform(-1,1,(h,w,1))
    return Image.fromarray(a.clip(0,255).astype('uint8'))
def scheda(w,h,lato,y,titolo,sotto):
    i=sfondo(w,h);s=icon.resize((lato,lato),Image.LANCZOS);i.paste(s,((w-lato)//2,y),s);d=ImageDraw.Draw(i)
    d.text((w/2,y+lato+34),titolo,font=f(38),fill=WHITE,anchor='mm');d.text((w/2,y+lato+74),sotto,font=f(19),fill=(122,202,254),anchor='mm')
    d.rectangle((0,h-42,w,h),fill=BLUE);d.text((22,h-21),'SPDW Factory Lab',font=f(18),fill='white',anchor='lm');d.text((w-22,h-21),B,font=f(18),fill='white',anchor='rm')
    return i
q=lambda i,o:i.quantize(256,dither=Image.Dither.FLOYDSTEINBERG).save('art/'+o)
b=Image.new('RGBA',(128,128),(9,24,33,255));b.alpha_composite(icon.resize((112,112),Image.LANCZOS),(8,8));q(b.convert('RGB'),'icon0.png')
avvio=scheda(960,544,190,92,'Kodi for PS Vita','21.3 Omega');q(avvio,'pic0.png');avvio.save('art/splash.jpg',quality=93,subsampling=0)
q(scheda(840,500,150,60,'Kodi for PS Vita','21.3 Omega'),'bg.png')
s=Image.new('RGB',(280,158),(26,33,35));d=ImageDraw.Draw(s);d.rectangle((0,0,280,34),fill=BLUE);d.text((14,17),'Kodi',font=f(17),fill='white',anchor='lm')
d.text((140,96),'Start',font=f(44),fill=WHITE,anchor='mm');q(s,'startup.png')
