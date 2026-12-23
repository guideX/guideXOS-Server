#include "kernel/protected_notepad_model.h"
#include "font.h"
using kernel::protected_notepad::Document;
using u64=uint64_t;
using u32=uint32_t;
using u8=uint8_t;
inline void* operator new(size_t,void* p) noexcept { return p; }
static long call(u64 n,u64 a=0,u64 b=0,u64 c=0,u64 d=0,u64 e=0) {
    register u64 r8 asm("r8")=e;
    asm volatile("int $0x80" : "+a"(n) : "D"(a),"S"(b),"d"(c),"c"(d),"r"(r8) : "memory","cc");
    return static_cast<long>(n);
}
struct Event { u32 type; int32_t x,y; u32 value,mods; };
struct Upload { u32 x,y,w,h,stride; u32 pixels[120]; };
static Upload upload;
static Event event;
static u64 window;
static const char path[]="/Documents/NOTE.TXT";
static Document* doc;
static u32 top, drag, status;
static constexpr u32 Cols=38, Rows=8;
static int positions[Rows][Cols+1];
static u32 cursorRow,cursorCol;
static const char* const messages[]={"SAVED","MODIFIED","OPEN FAILED","SAVE FAILED","OPENED","NEW","LIMIT"};
static long doccall(u32 op,u64 obj=0,const void* ptr=nullptr,u32 n=0,u32 off=0) {
    return call(op,1,obj,reinterpret_cast<u64>(ptr),n,off);
}
static void locate(u32 p,u32& row,u32& col) {
    row=col=0;
    for(u32 i=0;;++i) {
        if(col==Cols && i<doc->size() && doc->data()[i]!='\n') { ++row; col=0; }
        if(i==p || i==doc->size()) return;
        if(doc->data()[i]=='\n') { ++row; col=0; } else ++col;
    }
}
static u32 point(u32 row,u32 col) {
    u32 r=0,c=0;
    for(u32 i=0;;++i) {
        if(c==Cols && i<doc->size() && doc->data()[i]!='\n') { ++r; c=0; }
        if(r==row && (c>=col || i==doc->size() || doc->data()[i]=='\n')) return i;
        if(i==doc->size()) return i;
        if(doc->data()[i]=='\n') { ++r; c=0; } else ++c;
    }
}
static void layout() {
    locate(doc->cursor(),cursorRow,cursorCol);
    if(cursorRow<top) top=cursorRow;
    if(cursorRow>=top+Rows) top=cursorRow-Rows+1;
    for(u32 r=0;r<Rows;++r) for(u32 c=0;c<=Cols;++c) positions[r][c]=-1;
    u32 r=0,c=0;
    for(u32 i=0;i<=doc->size();++i) {
        if(c==Cols && i<doc->size() && doc->data()[i]!='\n') { ++r; c=0; }
        if(r>=top && r<top+Rows && c<=Cols) positions[r-top][c]=i;
        if(i==doc->size()) break;
        if(doc->data()[i]=='\n') { ++r; c=0; } else ++c;
    }
}
static bool glyph(char ch,u32 x,u32 y) {
    return ch>=32 && ch<=126 && x<5 && y<7 && (font[ch-32][x] & (1u<<y));
}
static bool word(const char* s,u32 x,u32 y) {
    if(y>=7) return false;
    while(*s && x>=6) { ++s; x-=6; }
    return *s && glyph(*s,x,y);
}
static u32 pixel(u32 x,u32 y) {
    const u32 ink=0xff23374du, paper=0xfff4f7fbu, blue=0xff9cc9f5u;
    if(y<16) {
        u32 part=x/80;
        const char* label=part==0?"NEW":part==1?"OPEN":"SAVE";
        return (y==15 || x%80==0 || word(label,x%80>=8?x%80-8:99,y>=4?y-4:99)) ? ink : 0xffd8e6f4u;
    }
    if(y>=112) {
        const char* s=messages[status];
        return word(s,x>=4?x-4:999,y>=113?y-113:99)? ink:0xffd8e6f4u;
    }
    u32 row=(y-16)/12, gy=(y-16)%12;
    if(x<4) return paper;
    u32 col=(x-4)/6,gx=(x-4)%6;
    if(col>Cols || row>=Rows) return paper;
    int p=positions[row][col];
    u32 a=doc->anchor(),b=doc->cursor();
    if(a>b) { u32 t=a;a=b;b=t; }
    bool selected=p>=0 && static_cast<u32>(p)>=a && static_cast<u32>(p)<b;
    bool caret=cursorRow==top+row && cursorCol==col && gx==0 && gy<10;
    if(caret || (p>=0 && static_cast<u32>(p)<doc->size() &&
        glyph(doc->data()[p],gx,gy>=2?gy-2:99))) return ink;
    return selected?blue:paper;
}
static bool render() {
    layout();
    for(u32 y=0;y<120;++y) for(u32 x=0;x<240;x+=120) {
        upload.x=x; upload.y=y; upload.w=120; upload.h=1; upload.stride=480;
        for(u32 k=0;k<120;++k) upload.pixels[k]=pixel(x+k,y);
        if(call(0x1102,1,window,reinterpret_cast<u64>(&upload),sizeof(upload))<0) return false;
    }
    return true;
}
static void open_doc() {
    long h=doccall(0x1201,1,path,sizeof(path)-1);
    if(h<0) { status=2; return; }
    // Separate staging pages keep the current document intact on read failure.
    char* tmp=reinterpret_cast<char*>(0x00007f8000006000ull);
    u32 n=0; bool ok=true;
    while(n<4096) {
        u32 count=4096-n<512?4096-n:512;
        long r=doccall(0x1202,h,tmp+n,count,n);
        if(r<0 || static_cast<u64>(r)>count) { ok=false; break; }
        if(!r) break;
        n+=r;
    }
    if(doccall(0x1206,h)<0) ok=false;
    if(ok && doc->load(tmp,n)) { top=0; status=4; } else status=2;
}
static void save_doc() {
    long h=doccall(0x1201,3,path,sizeof(path)-1);
    if(h<0) { status=3; return; }
    bool ok=doccall(0x1203,h)==0;
    u32 n=doc->size(),pos=0;
    while(ok && pos<n) {
        u32 count=n-pos<512?n-pos:512;
        if(doccall(0x1204,h,doc->data()+pos,count)!=count) ok=false;
        pos+=count;
    }
    if(ok) ok=doccall(0x1205,h)==0;
    char* tmp=reinterpret_cast<char*>(0x00007f8000006000ull);
    pos=0;
    while(ok && pos<n) {
        u32 count=n-pos<512?n-pos:512;
        if(doccall(0x1202,h,tmp,count,pos)!=count) { ok=false; break; }
        for(u32 i=0;i<count;++i) if(tmp[i]!=doc->data()[pos+i]) ok=false;
        pos+=count;
    }
    if(doccall(0x1206,h)<0) ok=false;
    if(ok) { doc->mark_saved(); status=0; } else status=3;
}
static void action(u32 a) {
    if(a==0) { doc->reset(); top=0; status=5; }
    else if(a==1) open_doc();
    else save_doc();
}
static void changed() { if(doc->modified()) status=1; }
extern "C" void app_main() {
    doc=new (reinterpret_cast<void*>(0x00007f8000004000ull)) Document();
    long w=call(0x1101,1,240,120);
    if(w<0) return;
    window=w; status=5;
    if(!render()) goto close;
    for(;;) {
        long n=call(0x1103,1,window,reinterpret_cast<u64>(&event),sizeof(event));
        if(n<0) break;
        if(!n) continue;
        bool redraw=false;
        if(event.type==3) {
            u32 k=event.value; bool shift=event.mods&1, ctrl=event.mods&2;
            if(ctrl && (k=='n'||k=='N'||k=='o'||k=='O'||k=='s'||k=='S')) {
                action(k=='n'||k=='N'?0:k=='o'||k=='O'?1:2); redraw=true;
            } else if(k==27) break;
            else if(k==0x102) { doc->left(shift); redraw=true; }
            else if(k==0x103) { doc->right(shift); redraw=true; }
            else if(k==0x100 || k==0x101) { doc->vertical(k==0x101,shift); redraw=true; }
            else if(k==0x104 || k==0x105) { doc->move(k==0x104?doc->line_start(doc->cursor()):doc->line_end(doc->cursor()),shift); redraw=true; }
            else if(k==0x106 || k==8 || k==127) { doc->erase(k!=0x106); changed(); redraw=true; }
            else if(k==13 || k==10) { if(!doc->insert_byte('\n')) status=6; else changed(); redraw=true; }
        } else if(event.type==4) {
            u32 k=event.value;
            if(k>=32 && k<=126 && !(event.mods&2)) {
                if(!doc->insert_byte(static_cast<char>(k))) status=6; else changed();
                redraw=true;
            }
        } else if(event.type==6 && event.value==1) {
            if(event.y>=0 && event.y<16 && event.x>=0 && event.x<240) { action(event.x/80); redraw=true; }
            else if(event.y>=16 && event.y<112 && event.x>=0) {
                u32 c=(event.x>=4?(event.x-4+3)/6:0); if(c>Cols)c=Cols;
                doc->move(point(top+(event.y-16)/12,c)); drag=1; redraw=true;
            }
        } else if(event.type==5 && drag && event.y>=16 && event.y<112 && event.x>=0) {
            u32 c=(event.x>=4?(event.x-4+3)/6:0); if(c>Cols)c=Cols;
            doc->move(point(top+(event.y-16)/12,c),true); redraw=true;
        } else if(event.type==7) drag=0;
        else if(event.type==9) break;
        if(redraw && !render()) break;
    }
close:
    call(0x1105,1,window);
}
