#pragma once
enum {NEC=1,DISABLE_LED_FEEDBACK=0,IRDATA_FLAGS_IS_REPEAT=1,IRDATA_FLAGS_WAS_OVERFLOW=2,IRDATA_FLAGS_PARITY_FAILED=4};
struct {
  struct {int protocol=NEC,flags=0,address=0,command=0;} decodedIRData;
  bool ready=false;
  void begin(int pin,int feedback){assert(pin==11&&!feedback);}
  bool decode(){return ready;}
  void resume(){ready=false;}
} IrReceiver;
