#pragma once
// Tiny desktop harness. The AVR compiler and Arduino IDE never include this file.
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#define F(s) s
#define ARDUINO_AVR_UNO 1
#define _BV(n) (1 << (n))
enum {LOW=0,HIGH=1,INPUT=0,OUTPUT=1,INPUT_PULLUP=2,LED_BUILTIN=13,A0=14,A1,A2,A3,FALLING=2,INTF0=0};
unsigned int EIFR=0;
int modes[20]={}, pins[20]={}, analog[4]={512,340,710,35};
uint32_t clockMs=0, clockUs=0;
void (*edge)()=nullptr;
uint32_t millis(){ return clockMs; }
uint32_t micros(){ return clockUs; }
int analogRead(int p){ return analog[p-A0]; }
void pinMode(int p,int m){modes[p]=m;}
void digitalWrite(int p,int v){pins[p]=v;}
int digitalPinToInterrupt(int p){return p-2;}
void attachInterrupt(int n,void (*fn)(),int mode){assert(n==0&&mode==FALLING);edge=fn;}
void detachInterrupt(int n){assert(n==0);edge=nullptr;}
void noInterrupts(){}
void interrupts(){}
struct {
  std::string in;
  void begin(int baud){assert(baud==115200);}
  int available(){return int(in.size());}
  char read(){char c=in.at(0);in.erase(0,1);return c;}
  template<typename T> void print(T v){std::cout<<v;}
  void print(float v,int n){std::cout<<std::fixed<<std::setprecision(n)<<v;}
} Serial;
