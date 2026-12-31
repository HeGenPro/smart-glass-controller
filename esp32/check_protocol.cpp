// 本机验证。复用 ESP32 实际解析器，脚本无串口访问。运行方法见手册。
#include "GlassBridge/Protocol.h"
#include <cassert>
#include <iostream>
#include <fstream>
#include <string>

using std::string;
const string ok = R"({"mode":"CLEAR","target":"CLEAR","output":"FOG","enabled":false,"reason":"MANUAL","humidity":43.2,"temp":21.2,"light":123,"rain":512,"uv":0,"seq":42,"ack":"CLEAR","pending":true,"uptime_ms":350})";
string amend(string s, string before, string after) {
  auto pos=s.find(before);
  assert(pos!=string::npos);
  return s.replace(pos,before.size(),after);
}
int responses(const string& bytes, const char *command="CLEAR", uint32_t previous=41) {
  JsonDocument d;
  glass::FrameReader reader;
  int accepted=0;
  for(char c: bytes) {
    if(reader.push(c,command,previous,d)){
      assert(d["ack"]==command);
      ++accepted;
    }
  }
  return accepted;
}
int main(int argc, char **argv){
  string status=amend(ok,"\"ack\":\"CLEAR\"","\"ack\":\"STATUS\"")+"\n";
  string autoMsg=amend(ok,"\"ack\":\"CLEAR\"","\"ack\":\"\"")+"\n";
  string fog=amend(amend(ok,"\"mode\":\"CLEAR\"","\"mode\":\"FOG\""),"\"ack\":\"CLEAR\"","\"ack\":\"FOG\"");
  fog=amend(amend(fog,"\"target\":\"CLEAR\"","\"target\":\"FOG\""),"\"pending\":true","\"pending\":false");
  string automatic=amend(amend(ok,"\"mode\":\"CLEAR\"","\"mode\":\"AUTO\""),"\"ack\":\"CLEAR\"","\"ack\":\"AUTO\"");
  automatic=amend(automatic,"MANUAL","DEFAULT");
  assert(responses(ok+"\r\n")==1);                           // 接受已选模式、等待切换
  assert(responses(fog+"\n","FOG")==1);
  assert(responses(automatic+"\n","AUTO")==1);
  assert(responses(autoMsg+status,"STATUS",0)==1);
  assert(responses(status)==0);
  assert(responses(autoMsg)==0);
  assert(responses(ok)==0);                                  // 不接受半行
  assert(responses(ok+"\n","CLEAR",42)==0);                 // 序号未变
  assert(responses(ok+"\n","CLEAR",40)==0);                 // 序号跳过
  assert(responses(amend(ok,"42","0")+"\n","CLEAR",UINT32_MAX)==1);
  assert(responses(amend(ok,"21.2","null")+"\n")==1);
  assert(responses(amend(ok,"43.2","null")+"\n")==1);
  assert(responses(amend(ok,"43.2","109.9")+"\n")==0);
  assert(responses(amend(ok,"512","1024")+"\n")==0);
  assert(responses(amend(ok,"\"uv\":0,","")+"\n")==0);
  assert(responses(amend(ok,"false","0")+"\n")==0);
  assert(responses(amend(ok,"FOG","AUTO")+"\n")==0);
  assert(responses(amend(ok,"CLEAR","AUTO")+"\n")==0);
  assert(responses(string(990,'!')+ok+"\n"+ok+"\n")==1);    // 超长行后重新同步
  assert(responses("!@#$\n{garbage}\n"+autoMsg+ok+"\n")==1);
  assert(responses(amend(ok,"MANUAL","OTHER")+"\n")==0);
  assert(responses(amend(ok,"true","false")+"\n")==0);
  assert(responses(amend(ok,"target\":\"CLEAR","target\":\"FOG")+"\n")==0);
  assert(responses(amend(ok,"21.2","81")+"\n")==0);
  assert(responses(amend(ok,"43.2","-1")+"\n")==0);
  assert(responses(amend(ok,"512","51.2")+"\n")==0);
  assert(responses(amend(ok,"512","true")+"\n")==0);
  assert(responses(amend(ok,"MANUAL","HOT")+"\n")==0);
  assert(responses(amend(automatic,"DEFAULT","MANUAL")+"\n","AUTO")==0);
  assert(responses(amend(ok,"CLEAR","CLE\rAR")+"\n")==0);
  std::cout<<"PASS: 30 frame checks\n";
  if(argc>1){
    std::ifstream file(argv[1]);
    assert(file.is_open());
    string line;
    unsigned total=0, matched=0;
    uint32_t previous=0;
    while(std::getline(file,line)){
      JsonDocument d;
      assert(!deserializeJson(d,line) && glass::valid(d));
      const char *ack=d["ack"].as<const char*>();
      bool expect=glass::mode(ack)||!strcmp(ack,"STATUS");
      assert(responses(line+"\n", expect?ack:"STATUS", previous)==int(expect));
      previous=d["seq"].as<uint32_t>();
      ++total;
      if(expect) ++matched;
    }
    assert(total>0 && matched>0);
    std::cout<<"PASS: "<<total<<" Uno frames, "<<matched<<" matched replies\n";
  }
}
