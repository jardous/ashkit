#include "ash.h"
#include <clap/clap.h>
#include <lv2/atom/util.h>
#include <lv2/core/lv2.h>
#include <lv2/instance-access/instance-access.h>
#include <lv2/midi/midi.h>
#include <lv2/ui/ui.h>
#include <lv2/urid/urid.h>
#include <cairo/cairo-xlib.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <poll.h>
#include <thread>

namespace {
constexpr char uri[]="urn:ashkit:drums";
constexpr unsigned W=960,H=580;
struct Pad { const char* name; int key; unsigned color; };
constexpr Pad pads[]={
 {"Crash",77,0xe7b763},{"Ride",60,0xe7b763},{"Closed hat",49,0xe7b763},{"Open hat",54,0xe7b763},
 {"Tom 1",71,0x79c6be},{"Tom 2",69,0x79c6be},{"Tom 3",67,0x79c6be},{"Floor tom",65,0x79c6be},
 {"Kick",36,0xfc805e},{"Snare",38,0xfc805e},{"Rimshot",37,0xfc805e},{"Side stick",42,0xfc805e}};

/** @brief Match alternate AD2 strokes to the visible kit. */
int pad(int n){
 if(n>=65&&n<=72)return 7-(n-65)/2;
 if(n>=48&&n<=59)return n<54?2:3;
 if(n==45||(n>=60&&n<=62)||(n>=84&&n<=86))return 1;
 if(n==46||((n&1)&&((n>=77&&n<=81)||(n>=89&&n<=93))))return 0;
 if(n==36)return 8;
 if(n==38||n==40||n==43)return 9;
 if(n==37||n==39||n==41)return 10;
 if(n==42||n==44||n==75)return 11;
 return -1;
}

struct Bus {
 std::atomic<unsigned> request{},flash{};
 std::atomic<bool> bloodshot{};
 const clap_host_t* host{};
 std::atomic<int> pendingKit{-1};
 /** @brief Notify the DAW on its main thread when the editor changes kits. */
 void selectKit(bool value){
   if(bloodshot.exchange(value)==value)return;
   if(host)host->request_callback(host);
   else pendingKit.store(value);
 }
};
struct Engine:Bus{
 const float* kitPort{};
 bool applied{};
 uint64_t id{};
 double step{};
 float *l{},*r{};
 unsigned pos{},count{};
 const LV2_Atom_Sequence* seq{};
 LV2_URID midi{};
 /** @brief Free the Blood player after processing stops. */
 ~Engine(){stop();}
 /** @brief Start with a fresh voice pool. */
 bool start(double rate){
   stop();
   if(!std::isfinite(rate)||rate<8000||rate>384000)return false;
   step=48000/rate;
   id=ash_new();
   applied=false;
   return id!=0;
 }
 /** @brief Release the player once. */
 void stop(){if(id)ash_free(id);id=0;}
 /** @brief Silence tails on transport resets. */
 void reset(){if(id)ash_render(id,step,255,0,nullptr,0,nullptr,0);}
 /** @brief Render only the frames before the next note. */
 void until(unsigned end){
   end=std::min(end,count);
   if(end<=pos)return;
   if(!ash_render(id,step,0,0,l+pos,end-pos,r+pos,end-pos)){
     std::fill(l+pos,l+end,0);std::fill(r+pos,r+end,0);
   }
   pos=end;
 }
 /** @brief Trigger a one-shot and signal its pad without touching X11. */
 void hit(unsigned t,int n,float v){
   if(t>=count||n<0||n>127||!(v>0))return;
   until(t);
   ash_render(id,step,n,v,nullptr,0,nullptr,0);
   int i=pad(n);
   if(i>=0)flash.fetch_or(1u<<i);
 }
 /** @brief Handle note-ons and all-sound-off on every MIDI channel. */
 void message(unsigned t,const uint8_t* d){
   if((d[0]&240)==144)hit(t,d[1],d[2]/127.f);
   if((d[0]&240)==176&&(d[1]==120||d[1]==123)){until(t);reset();}
 }
 /** @brief Consume pending mouse auditions at the next block boundary. */
 void begin(unsigned frames){
   pos=0;count=frames;
   bool selected=bloodshot.load();
   if(selected!=applied&&ash_render(id,step,254,selected?1.f:0.f,nullptr,0,nullptr,0))
     applied=selected;
   unsigned bits=request.exchange(0);
   for(int i=0;i<12;i++)if(bits&(1u<<i))hit(0,pads[i].key,.82f);
 }
};

/** @brief Paint an RGB swatch. */
void ink(cairo_t*c,unsigned rgb){cairo_set_source_rgb(c,(rgb>>16)/255.,((rgb>>8)&255)/255.,(rgb&255)/255.);}
/** @brief Draw one editor label. */
void label(cairo_t*c,int x,int y,int size,unsigned color,const char*s){
 ink(c,color);cairo_set_font_size(c,size);cairo_move_to(c,x,y);cairo_show_text(c,s);
}
#include "kit.hpp"

struct Editor {
 Bus& bus;
 LV2UI_Write_Function writePort{};
 LV2UI_Controller controller{};
 Display*d{};
 Window w{};
 std::atomic<bool> visible{true};
 std::jthread worker;
 /** @brief Bind to the instance's audition and meter atomics. */
 explicit Editor(Bus& b):bus(b){}
 /** @brief Stop drawing before releasing the X connection. */
 ~Editor(){if(worker.joinable()){worker.request_stop();worker.join();}if(d)XCloseDisplay(d);}
 /** @brief Embed a fixed-size X11 child in the DAW. */
 bool open(Window parent){
   if(!parent||d)return false;
   d=XOpenDisplay(nullptr);
   if(!d)return false;
   w=XCreateSimpleWindow(d,parent,0,0,W,H,0,0,0x141619);
   XStoreName(d,w,"Ashkit Studio");
   XSelectInput(d,w,ExposureMask|ButtonPressMask|StructureNotifyMask|PointerMotionMask|LeaveWindowMask);
   XMapWindow(d,w);XFlush(d);
   worker=std::jthread([this](std::stop_token token){loop(token);});
   return true;
 }
 /** @brief Process events only on this editor's private display connection. */
 void loop(std::stop_token token){
   XWindowAttributes attr{};
   if(!XGetWindowAttributes(d,w,&attr))return;
   auto*s=cairo_xlib_surface_create(d,w,attr.visual,W,H);
   auto*c=cairo_create(s);
   // Cache the metalwork so fast rolls only redraw the hit overlays.
   auto*art=cairo_image_surface_create(CAIRO_FORMAT_RGB24,W,H);
   auto*canvas=cairo_create(art);
   drawKit(canvas);cairo_destroy(canvas);
   int hover=-1,last=-1;
   unsigned prev=~0u,hold[12]{};
    bool shown=true,previousKit=false;
   pollfd fd{ConnectionNumber(d),POLLIN,0};
   while(!token.stop_requested()){
     while(XPending(d)){
       XEvent e;XNextEvent(d,&e);
       if(e.type==DestroyNotify)goto done;
       if(e.type==Expose)prev=~0u;
       if(e.type==LeaveNotify)hover=-1;
       if(e.type==MotionNotify)hover=target(e.xmotion.x,e.xmotion.y);
        if(e.type==ButtonPress&&e.xbutton.button==Button1){
          int choice=kitButton(e.xbutton.x,e.xbutton.y);
          if(choice>=0){bus.selectKit(choice==1);continue;}
         hover=target(e.xbutton.x,e.xbutton.y);
         if(hover>=0){
           unsigned bit=1u<<hover;
           bus.request.fetch_or(bit);bus.flash.fetch_or(bit);
         }
       }
     }
     if(visible.load()!=shown){
       shown=!shown;
       if(shown)XMapWindow(d,w);else XUnmapWindow(d,w);
       XFlush(d);
     }
     unsigned fresh=bus.flash.exchange(0),lights=0;
     for(int i=0;i<12;i++){
       if(fresh&(1u<<i))hold[i]=5;
       if(hold[i]){lights|=1u<<i;--hold[i];}
     }
      bool selected=bus.bloodshot.load();
      if(lights!=prev||last!=hover||selected!=previousKit){
        cairo_push_group(c);cairo_set_source_surface(c,art,0,0);cairo_paint(c);
        drawSelector(c,selected);previousKit=selected;
       highlight(c,lights,hover);cairo_pop_group_to_source(c);cairo_paint(c);
       XFlush(d);prev=lights;last=hover;
     }
     poll(&fd,1,24);
   }
   done:cairo_surface_destroy(art);cairo_destroy(c);cairo_surface_destroy(s);
 }
};

using P=const clap_plugin_t*;
struct Instrument {
 clap_plugin_t api{};
 Engine engine;
 std::unique_ptr<Editor> editor;
};
/** @brief Get the instance owned by this CLAP descriptor. */
Instrument& instance(P p){return *static_cast<Instrument*>(p->plugin_data);}
/** @brief Store one byte per instance so DAW projects recall their kit. */
bool saveKit(P p,const clap_ostream_t*out){
 uint8_t value=instance(p).engine.bloodshot.load();
 return out->write(out,&value,1)==1;
}
/** @brief Reject invalid state without changing the current selection. */
bool loadKit(P p,const clap_istream_t*in){
 uint8_t value{};
 if(in->read(in,&value,1)!=1||value>1)return false;
 instance(p).engine.bloodshot.store(value==1);
 return true;
}
const clap_plugin_state_t state{saveKit,loadKit};
/** @brief Mark editor changes on the CLAP main thread. */
void notifyHost(P p){
 auto*h=instance(p).engine.host;
 if(auto*s=static_cast<const clap_host_state_t*>(h->get_extension(h,CLAP_EXT_STATE)))
   s->mark_dirty(h);
}
/** @brief CLAP embedded X11 lifecycle. */
const clap_plugin_gui_t gui{
 [](P,const char*a,bool floating){return !floating&&a&&!strcmp(a,CLAP_WINDOW_API_X11);},
 [](P,const char**a,bool*f){*a=CLAP_WINDOW_API_X11;*f=false;return true;},
 [](P p,const char*a,bool f){
   auto&i=instance(p);
   if(i.editor||!gui.is_api_supported(p,a,f))return false;
   i.editor=std::make_unique<Editor>(i.engine);return true;
 },
 [](P p){instance(p).editor.reset();},
 [](P,double scale){return scale==1;},
 [](P,uint32_t*w,uint32_t*h){*w=W;*h=H;return true;},
 [](P){return false;},
 [](P,clap_gui_resize_hints_t*){return false;},
 [](P,uint32_t*,uint32_t*){return false;},
 [](P,uint32_t w,uint32_t h){return w==W&&h==H;},
 [](P p,const clap_window_t*w){return gui.is_api_supported(p,w->api,false)&&instance(p).editor->open(w->x11);},
 [](P,const clap_window_t*){return false;},
 [](P,const char*){},
 [](P p){instance(p).editor->visible=true;return instance(p).editor->w!=0;},
 [](P p){instance(p).editor->visible=false;return true;}
};
/** @brief Single stereo output and MIDI input for the instrument. */
const clap_plugin_audio_ports_t audioPorts{
 [](P,bool in){return in?0u:1u;},
 [](P,uint32_t n,bool in,clap_audio_port_info_t*a){
   if(n||in)return false;
   *a={0,"Stereo",CLAP_AUDIO_PORT_IS_MAIN,2,CLAP_PORT_STEREO,CLAP_INVALID_ID};return true;
 }};
const clap_plugin_note_ports_t notePorts{
 [](P,bool in){return in?1u:0u;},
 [](P,uint32_t n,bool in,clap_note_port_info_t*a){
   if(n||!in)return false;
   *a={0,CLAP_NOTE_DIALECT_MIDI|CLAP_NOTE_DIALECT_CLAP,CLAP_NOTE_DIALECT_MIDI,"AD2"};return true;
 }};
/** @brief Split a CLAP block at each note onset. */
clap_process_status process(P p,const clap_process_t*b){
 auto&e=instance(p).engine;
 if(!b->audio_outputs_count||!b->audio_outputs->data32||b->audio_outputs->channel_count<2)return CLAP_PROCESS_ERROR;
 e.l=b->audio_outputs->data32[0];e.r=b->audio_outputs->data32[1];
 e.begin(b->frames_count);
 auto*q=b->in_events;
 for(unsigned i=0;q&&i<q->size(q);i++){
   auto*h=q->get(q,i);
   if(h->space_id!=CLAP_CORE_EVENT_SPACE_ID)continue;
   if(h->type==CLAP_EVENT_MIDI)e.message(h->time,reinterpret_cast<const clap_event_midi_t*>(h)->data);
   if(h->type==CLAP_EVENT_NOTE_ON){
     auto*n=reinterpret_cast<const clap_event_note_t*>(h);
     e.hit(h->time,n->key,n->velocity);
   }
 }
 e.until(e.count);return CLAP_PROCESS_CONTINUE;
}
/** @brief Expose the editor and bus layouts to REAPER. */
const void* extension(P,const char*id){
 if(!strcmp(id,CLAP_EXT_STATE))return &state;
 if(!strcmp(id,CLAP_EXT_GUI))return &gui;
 if(!strcmp(id,CLAP_EXT_AUDIO_PORTS))return &audioPorts;
 if(!strcmp(id,CLAP_EXT_NOTE_PORTS))return &notePorts;
 return nullptr;
}
const char*features[]={CLAP_PLUGIN_FEATURE_INSTRUMENT,CLAP_PLUGIN_FEATURE_DRUM_MACHINE,nullptr};
const clap_plugin_descriptor_t desc={CLAP_VERSION,"local.ashkit.drums","Ashkit","Ashkit","","","","0.1.0","Synthesized drums",features};
/** @brief Create independent CLAP instruments with host-owned lifetime. */
const clap_plugin_factory_t factory{
 [](const clap_plugin_factory_t*){return 1u;},
 [](const clap_plugin_factory_t*,uint32_t i){return i?nullptr:&desc;},
 [](const clap_plugin_factory_t*,const clap_host_t*host,const char*name)->P{
   if(strcmp(name,desc.id))return nullptr;
   auto*i=new Instrument;
   i->engine.host=host;
   i->api={&desc,i,[](P){return true;},[](P p){delete &instance(p);},
    [](P p,double rate,uint32_t,uint32_t){return instance(p).engine.start(rate);},
    [](P p){instance(p).engine.stop();},[](P){return true;},[](P){},
     [](P p){instance(p).engine.reset();},process,extension,notifyHost};
   return &i->api;
 }};

/** @brief Locate a host feature by URI. */
void* feature(const LV2_Feature*const*f,const char*name){
 for(;f&&*f;f++)if(!strcmp((*f)->URI,name))return (*f)->data;
 return nullptr;
}
/** @brief LV2 MIDI sequence input and two audio outputs. */
const LV2_Descriptor lv{
 uri,
 [](const LV2_Descriptor*,double rate,const char*,const LV2_Feature*const*f)->LV2_Handle{
   auto*m=static_cast<LV2_URID_Map*>(feature(f,LV2_URID__map));
   auto e=std::make_unique<Engine>();
   if(!m||!e->start(rate))return nullptr;
   e->midi=m->map(m->handle,LV2_MIDI__MidiEvent);return e.release();
 },
 [](void*h,uint32_t n,void*v){
   auto&e=*static_cast<Engine*>(h);
   if(!n)e.seq=static_cast<LV2_Atom_Sequence*>(v);
   if(n==1)e.l=static_cast<float*>(v);
    if(n==2)e.r=static_cast<float*>(v);
    if(n==3)e.kitPort=static_cast<const float*>(v);
 },
 [](void*h){static_cast<Engine*>(h)->reset();},
 [](void*h,uint32_t frames){
    auto&e=*static_cast<Engine*>(h);
    if(e.kitPort&&e.pendingKit.load()<0)e.bloodshot.store(*e.kitPort>=.5f);
    e.begin(frames);
   if(e.seq){LV2_ATOM_SEQUENCE_FOREACH(e.seq,event){
     if(event->body.type==e.midi&&event->body.size>=3&&event->time.frames>=0&&event->time.frames<frames)
       e.message(event->time.frames,reinterpret_cast<const uint8_t*>(event+1));
   }}
   e.until(frames);
 },nullptr,[](void*h){delete static_cast<Engine*>(h);},nullptr};
/** @brief Send LV2 control edits from the host's UI thread. */
int flushKit(LV2UI_Handle handle){
 auto&ui=*static_cast<Editor*>(handle);
 int choice=ui.bus.pendingKit.exchange(-1);
 if(choice>=0){
   float value=choice;
   ui.writePort(ui.controller,3,sizeof value,0,&value);
 }
 return 0;
}
const LV2UI_Idle_Interface idle{flushKit};
/** @brief Share the editor with LV2 hosts supporting instance access. */
const LV2UI_Descriptor lvui{
 "urn:ashkit:editor",
 [](const LV2UI_Descriptor*,const char*,const char*,LV2UI_Write_Function write,LV2UI_Controller controller,LV2UI_Widget*w,const LV2_Feature*const*f)->LV2UI_Handle{
   auto*e=static_cast<Engine*>(feature(f,LV2_INSTANCE_ACCESS_URI));
   if(!e)return nullptr;
    auto ui=std::make_unique<Editor>(*e);
    ui->writePort=write;ui->controller=controller;
   if(!ui->open(reinterpret_cast<Window>(feature(f,LV2_UI__parent))))return nullptr;
   *w=reinterpret_cast<void*>(ui->w);return ui.release();
 },[](void*h){delete static_cast<Editor*>(h);},nullptr,
 [](const char*name)->const void*{return !strcmp(name,LV2_UI__idleInterface)?&idle:nullptr;}};
}
/** @brief Publish CLAP discovery data. */
extern "C" CLAP_EXPORT const clap_plugin_entry_t clap_entry={
 CLAP_VERSION,[](const char*){return true;},[](){},
 [](const char*name)->const void*{return strcmp(name,CLAP_PLUGIN_FACTORY_ID)?nullptr:&factory;}};
/** @brief Publish the LV2 instrument. */
LV2_SYMBOL_EXPORT const LV2_Descriptor* lv2_descriptor(uint32_t n){return n?nullptr:&lv;}
/** @brief Publish its X11 UI. */
LV2_SYMBOL_EXPORT const LV2UI_Descriptor* lv2ui_descriptor(uint32_t n){return n?nullptr:&lvui;}
