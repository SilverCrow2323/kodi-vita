extern int snprintf(char*,unsigned,const char*,...);
void vita_bootlog(const char*,...);static int id,frames,draws;
int glTexParameteri(void){return 0;}
int glBindTexture(void){return 0;}
int glVertexAttribPointer(void){return 0;}
int glEnableVertexAttribArray(void){return 0;}
int glDisableVertexAttribArray(void){return 0;}
int glActiveTexture(void){return 0;}
int glDeleteTextures(void){return 0;}
int glGetUniformLocation(void){return 0;}
int glUniform1f(void){return 0;}
int glEnable(void){return 0;}
int glUniformMatrix4fv(void){return 0;}
int glIsTexture(int t){return 1;}
const char* glGetString(int n){return n==0x1F02?"OpenGL ES 2.0 VitaGL":n==0x1F03?"GL_OES_vertex_half_float":n==0x8B8C?"2.00 NVIDIA via Cg compiler":"SceGxm";}
int glGetAttribLocation(void){return 0;}
void glGenTextures(int c,unsigned*v){while(c--)*v++=++id;}
int glDisable(void){return 0;}
int glBindBuffer(void){return 0;}
void glDrawElements(int m,int c,int t,const void*p){draws++;}
int glUniform1i(void){return 0;}
int glTexImage2D(void){return 0;}
int glUseProgram(void){return 0;}
int glUniform4f(void){return 0;}
int glTexSubImage2D(void){return 0;}
int glPixelStorei(void){return 0;}
int glFinish(void){return 0;}
int glDeleteFramebuffers(void){return 0;}
int glClearColor(void){return 0;}
int glBlendFuncSeparate(void){return 0;}
int glBlendFunc(void){return 0;}
int glScissor(void){return 0;}
void glGetShaderInfoLog(int s,int m,int*l,char*b){if(l)*l=0;if(m)*b=0;}
int glDeleteShader(void){return 0;}
int glClear(void){return 0;}
int glBindFramebuffer(void){return 0;}
void glGetIntegerv(int n,int*v){static int vp[4]={0,0,960,544};if(n==0x0BA2||n==0x0C10)for(int i=0;i<4;i++)v[i]=vp[i];else *v=n==0x0D33?4096:0;}
void glGenBuffers(int c,unsigned*v){while(c--)*v++=++id;}
void glDrawArrays(int m,int f,int c){draws++;}
int glDeleteBuffers(void){return 0;}
int glBufferData(void){return 0;}
extern void ls_stat(void);__attribute__((weak)) void ls_stat(void){}
/* ux0:data/stress.txt: millisecondi di lavoro finto per ogni schermata, per provare una console sotto sforzo */
extern unsigned sceKernelGetProcessTimeLow(void);extern int sceIoOpen(const char*,int,int),sceIoRead(int,void*,unsigned),sceIoClose(int);
static void stress(void){static int ms=-1;if(ms<0){char b[8]={0};int f=sceIoOpen("ux0:data/stress.txt",1,0);ms=0;if(f>=0){sceIoRead(f,b,7);sceIoClose(f);for(char*c=b;*c>='0'&&*c<='9';c++)ms=ms*10+*c-'0';}}
unsigned t=sceKernelGetProcessTimeLow();while(sceKernelGetProcessTimeLow()-t<ms*1000u);}
void vglSwapBuffers(int a){stress();if(frames%100==50)ls_stat();extern int sceDisplayWaitVblankStart(void);sceDisplayWaitVblankStart();if(++frames%300==0)vita_bootlog("prova senza GPU: %d fotogrammi, %d disegni",frames,draws);}
int glViewport(void){return 0;}
int glUniform2f(void){return 0;}
int glShaderSource(void){return 0;}
void glGetShaderiv(int s,int n,int*v){*v=n==0x8B81;}
void glGetProgramiv(int s,int n,int*v){*v=n==0x8B82;}
void glGetProgramInfoLog(int s,int m,int*l,char*b){if(l)*l=0;if(m)*b=0;}
int glCreateShader(int t){return ++id;}
int glCreateProgram(void){return ++id;}
int glCompileShader(void){return 0;}
int glAttachShader(void){return 0;}
int vglWaitVblankStart(void){return 0;}
int vglUseTripleBuffering(void){return 0;}
void av_force_cpu_flags(int);int vglInitWithCustomThreshold(int a){av_force_cpu_flags(0);return 1;}
int glUniformMatrix3fv(void){return 0;}
int glUniform3f(void){return 0;}
int glReadPixels(void){return 0;}
int glLinkProgram(void){return 0;}
int glGenerateMipmap(void){return 0;}
void glGenFramebuffers(int c,unsigned*v){while(c--)*v++=++id;}
int glFramebufferTexture2D(void){return 0;}
int glDeleteProgram(void){return 0;}
int glCheckFramebufferStatus(int t){return 0x8CD5;}
static void spy(const char*w,void**m,void*ra,unsigned*sp){static int n;if(m&&*m)return;if(n++>3)return;vita_bootlog("SPIA %s mutex %p nullo, da %p",w,m,ra);char b[420];int k=0;extern int snprintf(char*,unsigned,const char*,...);b[0]=0;for(int i=0;i<700&&k<36;i++){unsigned v=sp[i];if(v>0x81001000&&v<0x82ea0000&&(v&1)){snprintf(b+k*9%405,12,"%08x ",v);k++;}}vita_bootlog("pila %s",b);}
static void trace(const char*w,void*m,void*ra,unsigned*sp){vita_bootlog("SPIA %s %p, da %p",w,m,ra);char b[420];int k=0;b[0]=0;for(int i=0;i<900&&k<40;i++){unsigned v=sp[i];if(v>0x81001000&&v<0x82ea0000&&(v&1)){snprintf(b+k*9,12,"%08x ",v);k++;}}vita_bootlog("pila %s",b);}
int __real_pthread_mutex_destroy(void**);int __wrap_pthread_mutex_destroy(void**m){static int n;unsigned x;if((unsigned)m>=0x82ea0000&&(unsigned)m<0x845d3000&&n++<2)trace("destroy",m,__builtin_return_address(0),&x);return __real_pthread_mutex_destroy(m);}
void __real_exit(int);void __wrap_exit(int c){unsigned x;trace("exit",(void*)c,__builtin_return_address(0),&x);__real_exit(c);}
void __real_abort(void);void __wrap_abort(void){unsigned x;trace("abort",0,__builtin_return_address(0),&x);__real_abort();}
