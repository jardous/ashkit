#include "studio.inc"

// Coordinates in the Bloodshot still. Depth extends the target along the shell.
struct Piece { int id,x,y,w,h,depth; double angle; };
constexpr Piece pieces[]={
 {4,392,138,55,33,66,0},{5,519,135,64,36,68,0},
 {6,662,166,72,40,80,.09},{7,714,323,94,52,108,.09},
 {9,277,319,83,52,40,-.08},{8,480,391,109,86,0,0},
 {0,226,116,106,54,0,-.09},{1,781,84,115,51,0,.13},
 {2,138,271,80,44,4,-.14}
};

/** @brief Share the projected surface coordinates between hover and audition. */
int target(double x,double y){
 for(int i=8;i>=0;--i){
   auto [id,cx,cy,w,h,depth,angle]=pieces[i];
   double dx=x-cx,dy=y-cy;
   double u=(dx*std::cos(angle)+dy*std::sin(angle))/w;
   double v=(dy*std::cos(angle)-dx*std::sin(angle))/h;
   double body=v-std::clamp(v,0.,double(depth)/h);
   if(id==8&&y>=223&&y<391&&std::abs(dx)<std::min(102.,54.+(y-223)*.52))return 8;
   if(u*u+body*body>1)continue;
   if(id==2)return v<0?3:2;
   if(id==9&&u*u+v*v>.72)return u<0?11:10;
   return id;
 }
 return -1;
}

/** @brief Decode the embedded PNG without DAW working-directory assumptions. */
cairo_status_t readPlate(void*ctx,unsigned char*out,unsigned count){
 auto&offset=*static_cast<unsigned*>(ctx);
 if(count>studio_png_len-offset)return CAIRO_STATUS_READ_ERROR;
 std::memcpy(out,studio_png+offset,count);
 offset+=count;
 return CAIRO_STATUS_SUCCESS;
}

/** @brief Composite the studio plate and the kick head's printed wordmark. */
void drawKit(cairo_t*c){
 unsigned offset=0;
 auto*plate=cairo_image_surface_create_from_png_stream(readPlate,&offset);
 cairo_set_source_surface(c,plate,0,0);
 cairo_paint(c);
 cairo_surface_destroy(plate);
 cairo_select_font_face(c,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_BOLD);
 cairo_save(c);
 cairo_translate(c,480,393);cairo_scale(c,1,.81);
 for(int i=-2;i<=2;++i){
   ink(c,0xbf2635);
   cairo_rectangle(c,6*i-1.6,-40+std::abs(i)*4,3.2,24-std::abs(i)*8);
   cairo_fill(c);
 }
 label(c,-65,16,24,0xe6e1d8,"A S H K I T");
 cairo_restore(c);
 ink(c,0x101115);cairo_rectangle(c,0,540,W,40);cairo_fill(c);
 ink(c,0x38383c);cairo_rectangle(c,0,540,W,1);cairo_fill(c);
 label(c,789,565,11,0xbfbabd,"AD2   /   DEFAULT MAP");
}

/** @brief Return the selected kit or -1 outside the two footer buttons. */
int kitButton(int x,int y){
 if(y<547||y>=574)return -1;
 if(x>=14&&x<112)return 0;
 if(x>=116&&x<226)return 1;
 return -1;
}

/** @brief Show the live selection independently of the cached artwork. */
void drawSelector(cairo_t*c,bool bloodshot){
 cairo_select_font_face(c,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_BOLD);
 for(int i=0;i<2;++i){
   bool active=i==int(bloodshot);
   ink(c,active?0x992536:0x303036);
   cairo_rectangle(c,i?116:14,547,i?110:98,27);cairo_fill(c);
   label(c,i?132:38,565,11,active?0xffffff:0xccc8c6,i?"BLOODSHOT":"ASHKIT");
 }
}

/** @brief Illuminate just the playing surface, with a quiet outline under the cursor. */
void highlight(cairo_t*c,unsigned lights,int hover){
 int selected=hover;
 for(auto p:pieces){
   unsigned mask=p.id==9?0xe00u:p.id==2?12u:1u<<p.id;
   bool hit=lights&mask;
   if(!hit&&(hover<0||!(mask&(1u<<hover))))continue;
   if(hit)for(int i=0;i<12;i++)if(lights&mask&(1u<<i))selected=i;
    cairo_save(c);
    cairo_translate(c,p.x,p.y);cairo_rotate(c,p.angle);cairo_scale(c,p.w,p.h);
    // Keep the label's text cursor from connecting to the drum outline.
    cairo_new_path(c);
    cairo_arc(c,0,0,.97,0,6.28318531);
   auto*light=cairo_pattern_create_radial(0,0,0,0,0,1);
   cairo_pattern_add_color_stop_rgba(light,0,1,.85,.58,hit?.54:.06);
   cairo_pattern_add_color_stop_rgba(light,1,1,.53,.27,0);
   cairo_set_source(c,light);cairo_fill_preserve(c);cairo_pattern_destroy(light);
   cairo_restore(c);
   cairo_set_source_rgba(c,1,.88,.68,hit?.85:.58);
   cairo_set_line_width(c,hit?2:1);cairo_stroke(c);
 }
 char text[96]="Click to play     /     Snare rim: left stick, right rimshot";
 if(selected>=0)std::snprintf(text,sizeof text,"%s     /     MIDI %d",pads[selected].name,pads[selected].key);
 cairo_select_font_face(c,"Sans",CAIRO_FONT_SLANT_NORMAL,CAIRO_FONT_WEIGHT_NORMAL);
 cairo_set_font_size(c,13);
 cairo_text_extents_t ext{};
 cairo_text_extents(c,text,&ext);
 label(c,480-ext.width/2,565,13,0xe2ded9,text);
}
