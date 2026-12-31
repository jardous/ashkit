#include <gtest/gtest.h>
#include "host.cpp"

/** @brief Switch before a mouse audition, clear tails and retain the selection on reset. */
TEST(Audio, KitSelection){
 for(int i:{0,1,4,5,6,7,8}){
   Engine e;
   ASSERT_TRUE(e.start(48000));
   float left[2048],right[2048],original[2048];
   e.l=left;e.r=right;
   e.request=1u<<i;e.begin(2048);e.until(2048);
   std::copy_n(left,2048,original);
   e.selectKit(true);e.request=1u<<i;e.begin(2048);e.until(2048);
   EXPECT_TRUE(e.applied);
   double energy=0,difference=0;
   for(int j=0;j<2048;++j){
     energy+=left[j]*left[j];
     difference+=std::abs(left[j]-original[j]);
   }
   EXPECT_GT(energy,.001);
   EXPECT_GT(difference,.01);
   e.reset();e.begin(2048);e.until(2048);
   EXPECT_TRUE(e.applied);
   for(float x:left)ASSERT_EQ(x,0);
   e.selectKit(false);e.begin(2048);e.until(2048);
   EXPECT_FALSE(e.applied);
 }
}

/** @brief Check CLAP serialization and malformed project data. */
TEST(State, Recall){
 Instrument a;
 a.api.plugin_data=&a;
 uint8_t byte=0;
 clap_ostream_t out{&byte,[](const clap_ostream_t*s,const void*v,uint64_t)->int64_t{
   *static_cast<uint8_t*>(s->ctx)=*static_cast<const uint8_t*>(v);return 1;
 }};
 clap_istream_t in{&byte,[](const clap_istream_t*s,void*v,uint64_t)->int64_t{
   *static_cast<uint8_t*>(v)=*static_cast<uint8_t*>(s->ctx);return 1;
 }};
 a.engine.bloodshot=true;
 ASSERT_TRUE(state.save(&a.api,&out));
 a.engine.bloodshot=false;
 ASSERT_TRUE(state.load(&a.api,&in));
 EXPECT_TRUE(a.engine.bloodshot.load());
 byte=2;EXPECT_FALSE(state.load(&a.api,&in));
 EXPECT_TRUE(a.engine.bloodshot.load());
}

/** @brief Verify LV2 host control changes and editor writes in both directions. */
TEST(State, Lv2Kit){
 Engine e;
 ASSERT_TRUE(e.start(48000));
 float choice=1,left[32],right[32];
 lv.connect_port(&e,1,left);lv.connect_port(&e,2,right);lv.connect_port(&e,3,&choice);
 lv.run(&e,32);EXPECT_TRUE(e.applied);
 Editor ui(e);
 ui.controller=&choice;
 ui.writePort=[](void*ctx,uint32_t port,uint32_t size,uint32_t format,const void*data){
   EXPECT_EQ(port,3u);EXPECT_EQ(size,sizeof(float));EXPECT_EQ(format,0u);
   *static_cast<float*>(ctx)=*static_cast<const float*>(data);
 };
 e.selectKit(false);flushKit(&ui);lv.run(&e,32);
 EXPECT_EQ(choice,0);EXPECT_FALSE(e.applied);
}

/** @brief Exercise cross-thread activation, exact offsets and reset at common rates. */
TEST(Audio, Timing){
 for(double rate:{44100.,48000.,96000.}){
   Engine e;
   ASSERT_TRUE(e.start(rate));
   std::jthread audio([&]{
     float l[512]{},r[512]{};
     e.l=l;e.r=r;e.begin(512);
     e.hit(96,36,.9);e.until(512);
     for(int i=0;i<96;i++)EXPECT_EQ(l[i],0);
     EXPECT_GT(*std::max_element(l,l+512),.1);
     e.reset();e.begin(512);e.until(512);
     for(float x:r)EXPECT_EQ(x,0);
   });
 }
}

/** @brief A full velocity rimshot must have its own transient even after gain matching. */
TEST(Audio, Rimshot){
 Engine head,rim;
 ASSERT_TRUE(head.start(48000));ASSERT_TRUE(rim.start(48000));
 float a[2048],b[2048],r[2048];
 head.l=a;head.r=r;rim.l=b;rim.r=r;
 head.begin(2048);head.hit(0,38,1);head.until(2048);
 rim.begin(2048);rim.hit(0,37,1);rim.until(2048);
 double aa=0,bb=0,ab=0;
 for(int i=0;i<2048;i++){
   aa+=a[i]*a[i];bb+=b[i]*b[i];ab+=a[i]*b[i];
 }
 EXPECT_GT(aa,1);EXPECT_GT(bb,1);
 EXPECT_LT(ab/std::sqrt(aa*bb),.95);
}

/** @brief Verify MIDI routing, including AD2 differences from GM. */
TEST(Midi, Map){
 EXPECT_EQ(pad(42),11);EXPECT_EQ(pad(49),2);EXPECT_EQ(pad(60),1);
 EXPECT_EQ(pad(65),7);EXPECT_EQ(pad(72),4);EXPECT_EQ(pad(46),0);
 EXPECT_EQ(pad(78),-1);
}

/** @brief Ensure each articulation has a reachable zone in the drum illustration. */
TEST(Editor, Zones){
 const int xy[][2]={{225,114},{780,84},{137,288},{137,250},{392,138},{520,135},
                     {661,166},{712,322},{480,391},{276,320},{331,372},{220,372}};
 for(int i=0;i<12;++i)EXPECT_EQ(target(xy[i][0],xy[i][1]),i);
 EXPECT_EQ(target(0,0),-1);
 EXPECT_EQ(target(220,500),-1);
}

/** @brief Ensure the shipping binary contains a decodable, full-size studio plate. */
TEST(Editor, Artwork){
 unsigned offset=0;
 auto*s=cairo_image_surface_create_from_png_stream(readPlate,&offset);
 EXPECT_EQ(cairo_surface_status(s),CAIRO_STATUS_SUCCESS);
 EXPECT_EQ(cairo_image_surface_get_width(s),960);
 EXPECT_EQ(cairo_image_surface_get_height(s),540);
 cairo_surface_destroy(s);
}

/** @brief Simulate a host embedding the UI and clicking the snare. */
TEST(Editor, Audition){
 auto*d=XOpenDisplay(nullptr);
 ASSERT_NE(d,nullptr);
 auto parent=XCreateSimpleWindow(d,DefaultRootWindow(d),0,0,W,H,0,0,0);
 XSync(d,false);
 Bus bus;
 {
   Editor editor(bus);ASSERT_TRUE(editor.open(parent));
   XEvent click{};click.type=ButtonPress;click.xbutton.window=editor.w;click.xbutton.button=Button1;
   click.xbutton.x=276;click.xbutton.y=320;
   XSendEvent(d,editor.w,False,ButtonPressMask,&click);XSync(d,false);
   for(int i=0;i<100&&!bus.request.load();i++)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    EXPECT_EQ(bus.request.load(),1u<<9);
    click.xbutton.x=160;click.xbutton.y=560;
    XSendEvent(d,editor.w,False,ButtonPressMask,&click);XSync(d,false);
    for(int i=0;i<100&&!bus.bloodshot.load();i++)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    EXPECT_TRUE(bus.bloodshot.load());
    EXPECT_EQ(bus.request.load(),1u<<9);
    EXPECT_EQ(kitButton(60,560),0);
    EXPECT_EQ(kitButton(114,560),-1);
 }
 XCloseDisplay(d);
}
