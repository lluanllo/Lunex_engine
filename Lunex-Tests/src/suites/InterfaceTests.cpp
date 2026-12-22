// Interface: moved from the standalone test test_ui.cpp
#include "../Suite.h"
#include "stpch.h"
#include "Interface/UILayout.h"
#include "Interface/UIText.h"
#include "Interface/UITween.h"
#include <cstdio>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace Suite_Interface {

using namespace Lunex; using namespace Lunex::UILayout;
int ok=0,bad=0;
void T(bool c,const char*n){ if(c)ok++; else {bad++; printf("FAIL %s\n",n);} }
bool R(const glm::vec4&r,float x,float y,float w,float h){ bool c=std::abs(r.x-x)<.01f&&std::abs(r.y-y)<.01f&&std::abs(r.z-w)<.01f&&std::abs(r.w-h)<.01f; if(!c)printf("  got %.2f %.2f %.2f %.2f want %.2f %.2f %.2f %.2f\n",r.x,r.y,r.z,r.w,x,y,w,h); return c; }
void S(const std::string&a,const std::string&b,const char*n){ if(a!=b)printf("  got '%s' want '%s'\n",a.c_str(),b.c_str()); T(a==b,n); }
Node Make(int preset,glm::vec2 p,glm::vec2 s){ Node n; Preset(preset,n.AnchorMin,n.AnchorMax,n.Pivot); n.Position=p;n.Size=s; return n; }
int RunSuite(){
  glm::vec4 screen(0,0,1920,1080);
  { Node c=Make(0,{0,0},{300,500}); c.Layout=Container::Vertical; c.Children={1,2}; std::vector<Node> n{c,Make(9,{0,0},{0,44}),Make(9,{0,0},{0,20})}; n[2].Natural={50,64};
    Arrange(n,0,screen); T(R(n[1].Rect,0,0,300,44),"stretched in a column keeps its height"); T(R(n[2].Rect,0,44+c.Spacing.y,300,64),"stretched in a column holds its text"); }
  { Node c=Make(0,{0,0},{300,100}); c.Layout=Container::Horizontal; c.Children={1}; std::vector<Node> n{c,Make(9,{0,0},{70,0})};
    Arrange(n,0,screen); T(R(n[1].Rect,0,0,70,100),"stretched in a row keeps its width"); }
  { std::vector<Node> n{Make(0,{10,20},{100,50})}; Arrange(n,0,screen); T(R(n[0].Rect,10,20,100,50),"top left"); }
  { std::vector<Node> n{Make(4,{0,0},{100,50})}; Arrange(n,0,screen); T(R(n[0].Rect,910,515,100,50),"center"); }
  { std::vector<Node> n{Make(8,{-10,-20},{100,50})}; Arrange(n,0,screen); T(R(n[0].Rect,1810,1010,100,50),"bottom right"); }
  { std::vector<Node> n{Make(9,{10,20},{30,40})}; Arrange(n,0,screen); T(R(n[0].Rect,10,20,1880,1020),"stretch margins"); }
  { Node a; a.AnchorMin={0.25f,1}; a.AnchorMax={0.75f,1}; a.Pivot={.5f,1}; a.Position={0,-10}; a.Size={0,60}; std::vector<Node> n{a}; Arrange(n,0,screen); T(R(n[0].Rect,480,1010,960,60),"half width bar"); }
  // Keep rect for every preset
  { glm::vec4 r(300,200,150,90), p(50,60,800,600); for(int i=0;i<10;i++){ Node a; Preset(i,a.AnchorMin,a.AnchorMax,a.Pivot); KeepRect(r,p,a.AnchorMin,a.AnchorMax,a.Pivot,a.Position,a.Size); std::vector<Node> n{a}; Arrange(n,0,p); T(R(n[0].Rect,300,200,150,90),"keep rect"); } }
  // Horizontal with grow
  { Node c=Make(0,{0,0},{500,100}); c.Layout=Container::Horizontal; c.Padding={10,5,10,5}; c.Spacing={10,10}; c.ChildAlign=3; c.Children={1,2,3};
    std::vector<Node> n{c,Make(0,{},{100,40}),Make(0,{},{50,40}),Make(0,{},{100,90})}; n[2].Grow=1; Arrange(n,0,screen);
    T(R(n[1].Rect,10,30,100,40),"row first"); T(R(n[2].Rect,120,30,260,40),"row grow"); T(R(n[3].Rect,390,5,100,90),"row last");
    n[2].Grow=0; n[0].ChildAlign=5; Arrange(n,0,screen); T(R(n[3].Rect,390,5,100,90),"row right"); T(R(n[2].Rect,330,30,50,40),"row right 2"); }
  // Vertical fit to content, stretched across
  { Node c=Make(0,{0,0},{300,1}); c.Layout=Container::Vertical; c.Padding=glm::vec4(10); c.Spacing={0,5}; c.FitHeight=true; c.Children={1,2};
    std::vector<Node> n{c,Make(0,{},{100,40}),Make(0,{},{50,60})}; n[1].AnchorMin={0,0}; n[1].AnchorMax={1,0}; Arrange(n,0,screen);
    T(R(n[0].Rect,0,0,300,125),"column fits"); T(R(n[1].Rect,10,10,280,40),"column child fills"); T(R(n[2].Rect,10,55,50,60),"column second"); }
  // Fit width of nested rows
  { Node c=Make(4,{0,0},{1,1}); c.Layout=Container::Horizontal; c.FitWidth=c.FitHeight=true; c.Padding=glm::vec4(8); c.Spacing={4,4}; c.Children={1,2}; Node t=Make(0,{},{1,1}); t.FitWidth=t.FitHeight=true; t.Natural={70,20};
    std::vector<Node> n{c,t,Make(0,{},{30,30})}; Arrange(n,0,screen); T(R(n[0].Rect,900,517,120,46),"fits a text and an icon"); T(R(n[1].Rect,908,525,70,20),"text natural"); }
  // Text wrapped: height for width
  { Node t=Make(0,{},{100,1}); t.FitHeight=true; t.HeightForWidth=[](float w){return 2000.0f/w;}; std::vector<Node> n{t}; Arrange(n,0,screen); T(R(n[0].Rect,0,0,100,20),"height for width"); }
  // Grid
  { Node c=Make(0,{0,0},{320,1}); c.Layout=Container::Grid; c.Columns=3; c.Spacing={10,10}; c.FitHeight=true; c.Children={1,2,3,4}; std::vector<Node> n{c,Make(0,{},{100,40}),Make(0,{},{100,40}),Make(0,{},{100,60}),Make(0,{},{100,40})};
    Arrange(n,0,screen); T(R(n[0].Rect,0,0,320,110),"grid fits"); T(R(n[3].Rect,220,0,100,60),"grid third"); T(R(n[4].Rect,0,70,100,40),"grid next row"); }
  // Scroll and content extent, ignore layout
  { Node c=Make(0,{0,0},{200,100}); c.Layout=Container::Vertical; c.Scroll={0,50}; c.Children={1,2,3}; std::vector<Node> n{c,Make(0,{},{100,80}),Make(0,{},{100,80}),Make(8,{},{10,10})}; n[3].IgnoreLayout=true;
    Arrange(n,0,screen); T(R(n[1].Rect,0,-50,100,80),"scrolled"); T(std::abs(n[0].Content.y-160)<.01,"content"); T(R(n[3].Rect,190,40,10,10),"ignored"); }
  T(std::abs(CanvasScale(ScaleMode::Fit,{1920,1080},{1280,1080},0)-2.f/3)<1e-4,"fit");
  T(std::abs(CanvasScale(ScaleMode::Blend,{1920,1080},{3840,540},.5f)-1)<1e-4,"blend");
  T(CanvasScale(ScaleMode::Pixels,{1920,1080},{3840,540},.5f)==1,"pixels");
  // Navigation: a 2x3 menu plus one on the side
  { std::vector<glm::vec4> r{{0,0,100,40},{0,50,100,40},{0,100,100,40},{200,60,100,40},{205,0,100,40}};
    T(Navigate(r,0,{0,1})==1,"down"); T(Navigate(r,1,{0,1})==2,"down 2"); T(Navigate(r,2,{0,1})==0,"wrap"); T(Navigate(r,2,{0,1},false)==-1,"no wrap"); T(Navigate(r,1,{1,0})==3,"right"); T(Navigate(r,3,{-1,0})==1,"left"); T(Navigate(r,0,{1,0})==4,"right top"); T(Navigate(r,0,{0,-1})==2,"wrap up"); T(Navigate(r,-1,{0,1})==0,"none focused"); T(Navigate({},-1,{0,1})==-1,"empty"); }
  // Data
  UIData::Set("player.health",35.0); UIData::Set("max",100.0); UIData::Set("name",std::string("Ana")); UIData::Set("ratio",0.256); UIData::Set("time",125.0); UIData::Set("neg",-0.001);
  S(UIData::Format("HP {player.health}/{max}"),"HP 35/100","format"); S(UIData::Format("{player.health / max:%}"),"35%","percent"); S(UIData::Format("{ratio:0.0%}"),"25.6%","percent decimals");
  S(UIData::Format("Hola {name}!"),"Hola Ana!","text"); S(UIData::Format("{time:mm:ss} {time:m:ss}"),"02:05 2:05","time"); S(UIData::Format("{max:00000}"),"00100","zeros"); S(UIData::Format("{max:+0}"),"+100","sign");
  S(UIData::Format("{nothing} {{x}}"),"{nothing} {x}","unknown and braces"); S(UIData::Format("{ratio}"),"0.256","plain"); S(UIData::Format("{neg:0.0}"),"0.0","no minus zero"); S(UIData::Format("{max*1.5:0}"),"150","expression"); S(UIData::Format("{unclosed"),"{unclosed","unclosed");
  S(UIData::Format("{max*1e2}"),"10000","exponent");
  bool e; T(UIData::Evaluate("player.health < 50 and max == 100",&e)==1&&e,"condition"); UIData::Evaluate("ghost+1",&e); T(!e,"unknown"); UIData::Evaluate("1 +",&e); T(!e,"syntax"); T(UIData::Evaluate("name",&e)==1&&e,"text is true"); UIData::Evaluate("1/0",&e); T(!e,"division");
  UIData::SetFallback([](const std::string&n,double&v,std::string&){ if(n!="saved")return false; v=7; return true; }); S(UIData::Format("{saved}"),"7","fallback");
  // CSV
  { auto r=Localization::ParseCsv("\xEF\xBB\xBFkey,en,es\r\nplay,Play,Jugar\r\nhi,\"Hello, \"\"you\"\"\",\"Hola\nmundo\"\r\n\r\nlast,x,"); T(r.size()==4,"rows"); S(r[2][1],"Hello, \"you\"","quotes"); S(r[2][2],"Hola\nmundo","newline"); T(r[3].size()==3&&r[3][2].empty(),"empty cell"); T(Localization::ParseCsv(Localization::WriteCsv(r))==r,"round trip"); T(Localization::ParseCsv("key;en\na;b\n")[1][1]=="b","semicolon"); }
  Localization::Parse("key,en,es\nplay,Play,Jugar\nscore,Score {max},Puntos {max}\nonly,English,\n"); S(Localization::Show("#play"),"Play","first language"); T(Localization::SetLanguage("es"),"set"); T(!Localization::SetLanguage("xx"),"unknown language"); S(Localization::Show("#score"),"Puntos 100","translated with data"); S(Localization::Show("#only"),"English","falls back"); S(Localization::Show("#missing"),"#missing","missing"); S(Localization::Show("plain"),"plain","plain");
  { std::filesystem::create_directories("loc"); std::ofstream("loc/a.csv")<<"key,en,es\na,A,B\n"; Localization::Load("loc"); S(Localization::Get("a"),"B","load keeps the language"); T(!Localization::Has("play"),"replaced"); std::ofstream("loc/b.csv")<<"key,en,fr\nb,X,Y\n"; Localization::Load("loc"); T(Localization::Languages().size()==3&&Localization::Has("b"),"reload"); std::filesystem::remove_all("loc"); }
  // Tweens
  for(int i=0;i<7;i++){ T(std::abs(Ease((UIEase)i,0))<1e-3&&std::abs(Ease((UIEase)i,1)-1)<1e-3,"ease ends"); }
  T(UIEaseByName("backout")==UIEase::BackOut&&UIEaseByName("?")==UIEase::Out,"names");
  { UITween t; t.From=0;t.To=10;t.Duration=1;t.Curve=UIEase::Linear;t.Delay=.5f; float v; T(t.Advance(.25f,v)&&v==0,"delay"); T(t.Advance(.75f,v)&&std::abs(v-5)<1e-4,"half"); T(!t.Advance(1,v)&&v==10,"end"); }
  { UITween t; t.From=0;t.To=10;t.Duration=1;t.Curve=UIEase::Linear;t.Loops=2;t.PingPong=true; float v; t.Advance(1.25f,v); T(std::abs(v-7.5f)<1e-4,"ping pong"); T(!t.Advance(1,v)&&v==0,"back at the start"); }
  { UITween t; t.To=1; t.Duration=1; t.Loops=0; float v; T(t.Advance(1000.5f,v),"forever"); }
  printf("%d ok, %d failed\n",ok,bad); return bad;
}

}

static LunexTests::Registrar s_Register("Interface", &Suite_Interface::RunSuite);
