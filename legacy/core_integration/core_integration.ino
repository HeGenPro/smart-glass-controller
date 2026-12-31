#include "DHT.h"//--------来源：hum
#include <math.h>//-------来源：temp
#include <IRremote.h>//--------来源：红外实验
//<-----------------------------整合头文件，接下来是前置set---------------------------->

#define DHTPIN 2
#define DHTTYPE DHT11
DHT dht(DHTPIN, DHTTYPE);

//-------------↑↑↑↑来源：hum↑↑↑↑----------------//


const int photocellPin_shine = A1; 
const int relayPin_shine=8;   
int Value_shine = 0;

//------------↑↑↑↑来源：shine↑↑↑↑---------------//

int analogPin_temp=A0;
int Astate_temp=0;
double temperature=0;
double Value_temp=0;
double RT_temp,T1_temp;
double T2_temp=298.15;
double R0_temp=10000;
double B_temp=3950;

//-------------↑↑↑↑来源：temp↑↑↑↑----------------//

const int analogPin_rain=A2;
const int digitalPin_rain=7; 
int Astate_rain=0; 
boolean Dstate_rain=0; 

//-------------↑↑↑↑来源：Raindrop↑↑↑↑----------------//

const int relayPin_relay=6; 

//-------------↑↑↑↑来源：relay↑↑↑↑----------------//

int RECV_PIN = 11; // 红外接收器连接的引脚
//int LED_BUILTIN = 13;
IRrecv irrecv(RECV_PIN);
decode_results results;

//-------------↑↑↑↑来源：红外实验↑↑↑↑----------------//

int buzzerPin = 9; // D3连接到蜂鸣器元件的基极

//-------------↑↑↑↑来源：有源蜂鸣器↑↑↑↑----------------//
bool flag=0;
//
//
//


//<-----------------整合初始化---------------------->
void setup()
{
  Serial.begin(9600);
  dht.begin();
  //-------来源：hum---------//

  /*Serial.begin(9600);*/
//因为第一行已经设置过波特率，故注释
  //-------来源：temp--------//

  pinMode(relayPin_shine,OUTPUT);
  //Serial.begin(9600); //原因同上，重复

  //-------来源：shine--------//

  pinMode(digitalPin_rain,INPUT); 
  //Serial.begin(9600);

  //-------来源：raindrop--------//
  pinMode(relayPin_relay, OUTPUT);//接连三个pinMode，排错优先
  
  //-------来源：relay--------//

  irrecv.enableIRIn(); // 启动红外接收器
  pinMode(LED_BUILTIN, OUTPUT); // 初始化内置LED为输出模式
  //-------来源：红外实验--------//

  pinMode(buzzerPin,OUTPUT); // 设置pinBuzzer脚为输出状态
  //-------来源：有源蜂鸣器--------//
}

//<---------------------------loop整合---------------------------------->

void loop()
{
    while(1){
    delay(1000);
    double h_hum= dht.readHumidity();
  /*
  Serial.print(F("Humidity: "));//------------------------------------输出1
  Serial.print(h_hum);
  Serial.println("%");
  */
  //-------来源：hum---------//

    Astate_temp=analogRead(analogPin_temp);
    Value_temp=5*double(Astate_temp)/1023;
    RT_temp=10000*Value_temp/(5-Value_temp);
    T1_temp=1/(log(RT_temp/R0_temp)/B_temp+1/T2_temp);
    temperature=T1_temp-273.15;
  /*
  Serial.print("Temperature for LM35 is: ");
  Serial.println(temperature,2);
  Serial.print("A0 ");
  Serial.println(Astate_temp);
  delay(1000);
  */
//-------来源：temp--------//

    Value_shine = analogRead(photocellPin_shine);
  /*
  Serial.println(Value_shine); 
  if(Value_shine >= 400) 
  {
    digitalWrite(relayPin_shine,LOW); 
  }
  else 
  {
    digitalWrite(relayPin_shine,HIGH); 
  }
  delay(1000);
  */
  //-------来源：shine--------//

    Astate_rain=analogRead(analogPin_rain);
  /*Serial.print("A0_rain: ");
  Serial.println(Astate_rain); */
    Dstate_rain=digitalRead(digitalPin_rain);
  /*Serial.print("D0_rain: ");
  Serial.println(Dstate_rain);
  delay(1000);*/
  //-------来源：raindrop--------//

    float sensorVoltage;
    float sensorValue;
    sensorValue = analogRead(A3);
    sensorVoltage = sensorValue/1024*3.3;
  /*
  Serial.print("传感器读数 = ");
  Serial.print(sensorValue);
  Serial.println("");
  Serial.print("传感器电压 = ");
  Serial.print(sensorVoltage);
  Serial.println(" V");
 
  delay(1000);*/
  //-------来源：紫外线--------//

  /*
  digitalWrite(relayPin_relay, HIGH); 
  delay(1000); 
  digitalWrite(relayPin_relay, LOW); 
  delay(1000);
  */
  //-------来源：relay--------//

//-------------------------------------------------------//
//                                                       //
//                      遥控器部分                        //
//                                                      //
//------------------------------------------------------//

if (irrecv.decode(&results)) {
  flag = 1; //进入遥控器控制
  if(results.value == 0xFFE21D){
    flag = 0;
    break;
  }
  //Serial.println(results.value, HEX); // 在串口监视器中打印红外码
  if (results.value == 0xFFA25D) { // 检查红外码是否匹配开灯信号
    //digitalWrite(LED_BUILTIN, HIGH);// 点亮LED

    digitalWrite(relayPin_relay, LOW); //模糊玻璃

    digitalWrite(buzzerPin, LOW); // 输出LOW电平，发声
    delay(1000); // 等待1000毫秒
    digitalWrite(buzzerPin, HIGH); // 输出HIGH电平，停止发声
    delay(1000);

  } else if (results.value == 0xFF629D) { // 检查红外码是否匹配关灯信号
    //digitalWrite(LED_BUILTIN, LOW); // 熄灭LED

    digitalWrite(relayPin_relay, HIGH);//透明玻璃

    digitalWrite(buzzerPin, LOW); // 输出LOW电平，发声
    delay(1000); // 等待1000毫秒
    digitalWrite(buzzerPin, HIGH); // 输出HIGH电平，停止发声
    delay(1000);

  }
irrecv.resume(); // 准备接收下一个信号
}//delay(100); // 简单的防抖延时
else{
  if(flag == 1){break;}
    if(h_hum<= 50.0 and Astate_rain >= 500 and Value_shine <= 200){//光照强的晴天
      digitalWrite(relayPin_relay, LOW); 
  }
    else if(Value_shine >200 and Astate_rain < 100){//下雨的阴天
      digitalWrite(relayPin_relay, HIGH);
  }
    else if(sensorValue >= 881){//紫外线过强的天气
      digitalWrite(relayPin_relay, LOW); 
  }
    else if(h_hum<= 50.0 and temperature >= 27.5 /*and Value_shine <=200*/){//高温天气
      digitalWrite(relayPin_relay, LOW); 
    }
  else{//默认
      digitalWrite(relayPin_relay, HIGH);
    }
    delay(1000);//1秒延迟
    }
  }
}

