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
PUBBLICA='public' in sys.argv[2:]
def logo(nome,larghezza):
    i=Image.open('art/src/'+nome).convert('RGBA');i=i.crop(i.getbbox());return i.resize((larghezza,round(i.height*larghezza/i.width)),Image.LANCZOS)
def nostro():
    # versione pubblica: il simbolo SPDW dell'autore al posto di quello di Kodi
    n=512;i=Image.new('RGBA',(n,n),(0,0,0,0));ImageDraw.Draw(i).rounded_rectangle((0,0,n-1,n-1),90,fill=(17,24,26,255))
    s=logo('spdw-symbol.png',380);i.alpha_composite(s,((n-s.width)//2,(n-s.height)//2));return i.resize((256,256),Image.LANCZOS)
icon=nostro() if PUBBLICA else Image.open(K+'/media/icon256x256.png').convert('RGBA')
icon.save('art/symbol.png')
# lo stesso simbolo senza riquadro, per avvio e LiveArea
if PUBBLICA: libero=logo('spdw-symbol.png',300)
else:
    libero=Image.open(K+'/tools/windows/packaging/uwp/media/SplashScreen.scale-200.png').convert('RGBA').crop((403,0,838,440));libero=libero.crop(libero.getchannel('A').point(lambda v:255*(v>90)).getbbox())
def simbolo(lato):
    i=Image.new('RGBA',(lato,lato),(0,0,0,0));k=lato/max(libero.size);l=libero.resize((round(libero.width*k),round(libero.height*k)),Image.LANCZOS);i.alpha_composite(l,((lato-l.width)//2,(lato-l.height)//2));return i
BLUE,WHITE,GREY=(18,160,199),(240,240,240),(160,176,182)
def sfondo(w,h):
    # stessa luce dello sfondo di Estuary, colorata con primary_background (0E597E)
    l=np.asarray(Image.open(K+'/addons/skin.estuary/extras/backgrounds/primary.jpg').convert('L').resize((w,h),Image.LANCZOS),float)/255
    a=l[...,None]**1.5*np.array([14,89,126])*.75+np.array([3,8,11]);a+=np.random.default_rng(1).uniform(-1,1,(h,w,1))
    return Image.fromarray(a.clip(0,255).astype('uint8'))
def scheda(w,h,lato,y,titolo,sotto):
    i=sfondo(w,h);d=ImageDraw.Draw(i)
    if PUBBLICA:  # il titolo del progetto, che non e' il marchio di Kodi
        s=logo('kodi-on-vita.png',w*7//10);i.paste(s,((w-s.width)//2,y+50),s)
    else:
        s=simbolo(lato);i.paste(s,((w-lato)//2,y),s);d.text((w/2,y+lato+34),titolo,font=f(38),fill=WHITE,anchor='mm')
    d.text((w/2,y+lato+74),sotto,font=f(19),fill=(122,202,254),anchor='mm')
    d.rectangle((0,h-42,w,h),fill=BLUE);d.text((22,h-21),'SPDW Factory Lab',font=f(18),fill='white',anchor='lm');d.text((w-22,h-21),B,font=f(18),fill='white',anchor='rm')
    return i
q=lambda i,o:i.quantize(256,dither=Image.Dither.FLOYDSTEINBERG).save('art/'+o)
b=Image.new('RGBA',(128,128),(9,24,33,255));b.alpha_composite(icon.resize((112,112),Image.LANCZOS),(8,8));q(b.convert('RGB'),'icon0.png')
avvio=scheda(960,544,190,92,'Kodi on Vita','21.3 Omega - unofficial port' if PUBBLICA else '21.3 Omega');avvio.save('art/splash.jpg',quality=93,subsampling=0)
p=Image.new('RGB',(960,544),(5,10,14));l=logo('spdw-factory.png',560);p.paste(l,((960-l.width)//2,205-l.height//2),l);q(p,'pic0.png')
q(scheda(840,500,150,60,'Kodi on Vita','21.3 Omega - unofficial port' if PUBBLICA else '21.3 Omega'),'bg.png')
s=Image.new('RGB',(280,158),(26,33,35));d=ImageDraw.Draw(s);d.rectangle((0,0,280,34),fill=BLUE);d.text((14,17),'Kodi',font=f(17),fill='white',anchor='lm')
d.text((140,96),'Start',font=f(44),fill=WHITE,anchor='mm');q(s,'startup.png')

# schermata di caricamento (BootScreen.c): immagini e caratteri in un file solo, gia' pronti
import struct
def pezzo(i):
    a=np.asarray(i.convert('RGBA')).astype(int).copy();a[...,:3]=a[...,:3]*a[...,3:]//255
    return struct.pack('<ii',i.width,i.height)+a.astype('uint8').tobytes()
def lettere(dim):
    c=f(dim);t,d=b'',b''
    for n in range(32,127):
        x0,y0,x1,y1=c.getbbox(chr(n),anchor='ls');w,h=max(0,x1-x0),max(0,y1-y0)
        t+=struct.pack('<6hI',w,h,x0,y0,round(c.getlength(chr(n))),0,len(d))
        if w and h:
            m=Image.new('L',(w,h));ImageDraw.Draw(m).text((-x0,-y0),chr(n),font=c,fill=255,anchor='ls');d+=m.tobytes()
    d+=bytes(-len(d)%4);return struct.pack('<I',len(d))+t+d
titolo=Image.new('RGBA',(620,104));d=ImageDraw.Draw(titolo);d.text((310,34),'Kodi on Vita',font=f(56),fill=WHITE,anchor='mm')
d.text((310,86),'21.3 Omega  -  unofficial port  -  '+B,font=f(18),fill=(122,202,254),anchor='mm')
dati=b''.join(map(pezzo,(logo('spdw-factory.png',560),logo('spdw-symbol.png',56),simbolo(158),titolo,logo('spdw-factory.png',112))))+lettere(16)+lettere(21)
open('art/boot.bin','wb').write(struct.pack('<4sI',b'SPB1',len(dati))+dati)
