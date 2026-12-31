#include "../GlassUno/GlassUno.ino"
using namespace glass;

static Sample nominal() {
  Sample s;
  s.firstDhtDone = true;
  s.humidity = 45; s.temp = 25; s.uv = 310; s.light = 350; s.rain = 580;
  return s;
}

static void policyTests() {
  Sample s = nominal();
  Controller c;
  c.tick(s, 2000); assert(c.reason==Cause::Default && !c.targetFog && c.outputFog);
  c.tick(s, 3499); assert(c.outputFog);
  c.tick(s, 3500); assert(!c.outputFog);
  s.uv=881; c.tick(s,3600); assert(c.reason==Cause::UV && c.targetFog);
  s.uv=860; c.tick(s,6350); assert(c.reason==Cause::UV && !c.outputFog);
  c.tick(s,6500); assert(c.outputFog);
  s.uv=839; c.tick(s,6800); assert(c.reason==Cause::Default && !c.targetFog);
  s.uv=890; c.tick(s,7300); assert(c.outputFog);
  s.light=200; s.rain=500; s.uv=100; c.tick(s,7500); assert(c.reason==Cause::Sun);
  s.light=220; s.humidity=53; s.rain=470;
  c.tick(s,7900); assert(c.reason==Cause::Sun);
  s.light=221; s.temp=27.5f; s.humidity=50;
  c.tick(s,8000); assert(c.reason==Cause::Hot);
  s.rain=99; c.tick(s,8500); assert(c.reason==Cause::Rain && !c.targetFog);
  s.uv=920; c.tick(s,8700); assert(c.reason==Cause::UV && c.targetFog);
  s.uv=0; s.rain=130; s.temp=26.5f; c.tick(s,9900); assert(c.reason==Cause::Hot);
  s.temp=26.4f; c.tick(s,10100); assert(c.reason==Cause::Default);
  s.temp=NAN; c.tick(s,10500); assert(c.reason==Cause::Sensor && c.targetFog);
  c.accept(Command::Clear,true); c.tick(s,10600); assert(!c.outputFog && c.seq==1);
  c.accept(Command::Fog,false); c.tick(s,10800); assert(c.targetFog && !c.outputFog && c.seq==1);
  c.accept(Command::Auto,true); c.tick(s,10900); assert(c.reason==Cause::Sensor && c.seq==2);
  c.tick(s,13600); assert(c.outputFog);
  c.seq=UINT32_MAX; c.accept(Command::Auto,true); assert(c.seq==0);
  s=nominal(); s.humidity=NAN; assert(!s.valid());
  s=nominal(); s.rain=-1; assert(!s.valid());
  assert(isnan(ntcC(0)) && isnan(ntcC(1023)) && fabs(ntcC(512)-25)<0.1);
  assert(ntcC(400)>ntcC(600));
  Controller rollover;
  rollover.accept(Command::Clear,true); rollover.tick(s,UINT32_MAX-1000);
  assert(!rollover.outputFog);
  rollover.accept(Command::Fog,true); rollover.tick(s,1998); assert(!rollover.outputFog);
  rollover.tick(s,1999); assert(rollover.outputFog);
}

static Command frame(Parser& p, const std::string& text, uint32_t now) {
  Command last = Command::None;
  for (char c:text) last=p.push(c,now);
  return last;
}
static void parserTests() {
  Parser p;
  assert(frame(p,"FOG\n",0)==Command::Fog);
  assert(frame(p,"CLEAR\r\n",10)==Command::Clear);
  assert(frame(p,"STATUS\n",20)==Command::Status);
  assert(frame(p,"AUTO\n",30)==Command::Auto);
  assert(frame(p,"fog\n",40)==Command::Error);
  assert(frame(p,"LONGFRAMEFOG\n",50)==Command::Error);
  assert(frame(p,std::string("FOG\0CLEAR\n",10),60)==Command::Error);
  assert(frame(p,"C\rLEAR\n",70)==Command::Error);
  assert(frame(p,"CL",80)==Command::None);
  assert(frame(p,"EAR\n",581)==Command::Error);
  assert(frame(p,"AUTO\n",582)==Command::Auto);
  assert(irCommand(1,0x45)==Command::None);
  assert(irCommand(0,0x46)==Command::Clear);
  assert(irCommand(0,0x99)==Command::None);
}

static void step(uint32_t now, std::string input="") {
  clockMs=now; clockUs=1000u*now;
  Serial.in+=input;
  loop();
  assert(!ENABLE_D6 && modes[6]==INPUT && !pins[6]);
  assert(pins[13] == !control.outputFog);
}
static void sendIr(uint32_t now, int cmd, int flags=0) {
  IrReceiver.decodedIRData.command=cmd;
  IrReceiver.decodedIRData.flags=flags;
  IrReceiver.ready=true;
  step(now);
  assert(!IrReceiver.ready);
}
static void sendDht(uint32_t now, bool valid) {
  step(now); assert(modes[2]==OUTPUT && !pins[2]);
  step(now+20); assert(edge);
  clockUs+=32; edge();
  clockUs+=160; edge();
  uint8_t frame[]={45,2,24,0,uint8_t(valid?71:70)};
  for (auto octet:frame)
    for (int i=7;i>=0;--i) {clockUs+=(octet & (1<<i))?120:76; edge();}
  step(now+28); assert(!edge);
}

int main() {
  policyTests(); parserTests();
  setup();
  step(10,"STATUS\n"); step(20,"CLEAR\n");
  assert(control.mode==Command::Clear && control.outputFog && buzzing);
  step(100); assert(!buzzing && pins[9]);
  step(500,"BAD\n"); assert(control.mode==Command::Clear);
  sendDht(2200,true); assert(fabs(sample.humidity-45.2f)<0.02);
  step(2999); assert(control.outputFog);
  step(3000); assert(!control.outputFog);
  step(3100,"FOG\r\n"); assert(control.targetFog && !control.outputFog);
  sendIr(3200,0x46,IRDATA_FLAGS_IS_REPEAT); assert(control.mode==Command::Fog);
  sendIr(3300,0x31); assert(control.mode==Command::Fog);
  sendIr(3400,0x47); assert(control.mode==Command::Auto && control.seq==2);
  sendIr(3500,0x45); assert(control.mode==Command::Fog);
  step(3550,"AUTO\n"); assert(!control.targetFog && control.seq==3);
  sendDht(4400,false); assert(isnan(sample.humidity) && control.reason==Cause::Sensor);
  step(6000); assert(control.outputFog);
  step(6600); step(6620); step(6628); assert(!edge && isnan(sample.humidity));
  sendDht(8800,true); assert(control.reason==Cause::Default);
  step(10328); assert(!control.outputFog);
  analog[0]=1023; step(10600,"STATUS\n"); assert(control.reason==Cause::Sensor);
  step(12600); step(13328); assert(control.outputFog);
}
