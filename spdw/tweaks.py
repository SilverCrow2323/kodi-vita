# Genera spdw/tweaks/Tweaks.xml: finestra "SPDW Tweaks" con la grafica di Estuary (colori e proporzioni),
# ma indipendente dalla skin in uso. Uso: tweaks.py <uscita> [cartella immagini]
import sys
M=sys.argv[2] if len(sys.argv)>2 else 'special://xbmc/media/tweaks/'
W,H,X,Y=1560,972,180,54;HEAD=84;STAT=128;ROW=74;N=8
BLUE,TINT,TEXT,GREY,LIGHT='FF12A0C7','FF1A2123','FFF0F0F0','FFA0A0A0','FF7ACAFE'
def img(x,y,w,h,c,t='white.png',e=''): return f'<control type="image"><left>{x}</left><top>{y}</top><width>{w}</width><height>{h}</height><texture colordiffuse="{c}">{M}{t}</texture><aspectratio>{"keep" if t!="white.png" else "stretch"}</aspectratio>{e}</control>\n'
def lab(x,y,w,h,s,c,t,a='left',i=''): return f'<control type="label"{i}><left>{x}</left><top>{y}</top><width>{w}</width><height>{h}</height><font>spdw{s}</font><textcolor>{c}</textcolor><selectedcolor>{c}</selectedcolor><shadowcolor>00000000</shadowcolor><align>{a}</align><aligny>center</aligny><label>{t}</label></control>\n'
def row(f):
    v=f'<visible>!String.IsEmpty(ListItem.Property(choice))</visible>';c=TEXT if f else 'FFD0D0D0';r=W-60
    s=img(0,0,r,ROW,BLUE) if f else img(24,ROW-1,r-48,1,'18FFFFFF')
    s+=f'<control type="image"><left>24</left><top>15</top><width>44</width><height>44</height><texture colordiffuse="{"FFFFFFFF" if f else LIGHT}">$INFO[ListItem.Icon]</texture><aspectratio>keep</aspectratio></control>\n'
    s+=lab(92,0,820,ROW,34,c,'$INFO[ListItem.Label]')
    if f:
        s+=lab(r-560,0,30,ROW,34,TEXT,'&lt;').replace('</control>',v+'</control>')+lab(r-44,0,30,ROW,34,TEXT,'&gt;').replace('</control>',v+'</control>')
        s+=lab(r-530,0,486,ROW,34,'FFFFFFFF','$INFO[ListItem.Label2]','center')
    else: s+=lab(r-530,0,486,ROW,34,LIGHT,'$INFO[ListItem.Label2]','center')
    return s
o='<?xml version="1.0" encoding="UTF-8"?>\n<window type="dialog">\n<defaultcontrol always="true">3</defaultcontrol>\n<controls>\n'
o+=img(0,0,1920,1080,'B0000000')+f'<control type="group"><left>{X}</left><top>{Y}</top><width>{W}</width><height>{H}</height>\n'
o+=img(0,0,W,H,TINT)+img(0,0,W,HEAD,BLUE)+lab(40,0,900,HEAD,40,'FFFFFFFF','SPDW Tweaks')+lab(W-640,0,600,HEAD,26,'FFE0F4FA','$INFO[Window.Property(build)]','right')
o+=img(0,HEAD,W,STAT,'FF11181A')
for i,(t,p) in enumerate((('CPU','cpu'),('Frame rate','fps'),('Memory in use','ram'),('Battery','battery'))):
    x=40+i*380;o+=lab(x,HEAD+12,350,34,26,GREY,t)+lab(x,HEAD+46,350,52,40,TEXT,f'$INFO[Window.Property({p})]')
x=40+2*380;y=HEAD+106
o+=img(x,y,320,8,'30FFFFFF')+f'<control type="progress" id="20"><left>{x}</left><top>{y}</top><width>320</width><height>8</height><texturebg colordiffuse="00FFFFFF">{M}white.png</texturebg><lefttexture></lefttexture><midtexture colordiffuse="{BLUE}">{M}white.png</midtexture><righttexture></righttexture><overlaytexture></overlaytexture></control>\n'
T=HEAD+STAT+10
o+=f'<control type="list" id="3"><left>30</left><top>{T}</top><width>{W-60}</width><height>{ROW*N}</height><orientation>vertical</orientation><onup>3</onup><ondown>3</ondown><onleft>noop</onleft><onright>noop</onright><pagecontrol>60</pagecontrol><scrolltime>120</scrolltime><itemlayout width="{W-60}" height="{ROW}">\n{row(0)}</itemlayout><focusedlayout width="{W-60}" height="{ROW}">\n{row(1)}</focusedlayout></control>\n'
o+=f'<control type="scrollbar" id="60"><left>{W-18}</left><top>{T}</top><width>8</width><height>{ROW*N}</height><orientation>vertical</orientation><showonepage>false</showonepage><texturesliderbackground colordiffuse="20FFFFFF">{M}white.png</texturesliderbackground><texturesliderbar colordiffuse="{BLUE}">{M}white.png</texturesliderbar><texturesliderbarfocus colordiffuse="{BLUE}">{M}white.png</texturesliderbarfocus></control>\n'
B=T+ROW*N+10
o+=img(0,B,W,H-B,'FF11181A')+lab(40,B+12,W-80,56,30,TEXT,'$INFO[Container(3).ListItem.Property(help)]')+lab(40,B+76,W-80,44,26,GREY,'Left / Right or Cross: change      Circle or SELECT: close      Changes are saved right away')
o+='</control>\n</controls>\n</window>\n'
print('piede',B,H-B);open(sys.argv[1],'w').write(o)
