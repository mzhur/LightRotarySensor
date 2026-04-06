#define ID 235 // Выключатель у входа в спальне
#define STR_HELPER(x) #x
#define STR(x) STR_HELPER(x)
//233 Выключатель у кровати в спальне моя сторона
//234 Выключатель у кровати в спальне сторона Инны
//235 Выключатель у входа в спальне
//236 Выключатель в гостинной над столом
// Подключение датчика движения для IP 237
//237 Выключатель в ванной
//#define PIN_IR 5
//238 Выключатель в гостинная у входа
//239 Выключатель над столешницей
//240 Выключатель детская у входа
#include <Arduino.h>
#include <ArduinoJson.h>
#include <SPI.h>
#include <Ethernet2.h>
#include <PubSubClient.h>
#include <EthernetUdp2.h>
#include <Button2.h>
#include <lighting.h>
#include <util/atomic.h>
//#define NUM_LEDS 8
//#define DATA_PIN 6
//#define SERIAL_DEBUG 9600
//#define LOG_TOPIC "englishmile/sensors/log"
#define PIN_SIGNAL_A 2
#define PIN_SIGNAL_B 3
#define PIN_BUTTON 4
#define ETH_RESET_PIN 9 //для выключателя 234 нужно заменить на 5
#define COMMON_GROUND
#define BACKLIGHT_PORT 7031
//#define ROTARY_BACKLIGHT
#define IP_END_BYTE ID 
#define SETUP_TOPIC0 "englishmile/sensors/" STR(ID) "/master"
#define SETUP_TOPIC1 "englishmile/sensors/" STR(ID) "/slave"
// Управление подсветкой
#define SETUP_TOPIC2 "englishmile/light/" STR(ID) "/set"
#define MQTT_NAME "englishmile-light-sensor-" STR(ID)
#define MAXIMUM_JSON_LEN 80 
#define DEBOUNCE 50
#define LONGCLICK 350
#define UDP_PACKET_SIZE 7
#define DIRECTION 0
#define BIT_INCREMENT 1
#define RECONNECT_INTERVAL 5000
byte mac[] = {0xDE, 0xAD, 0xBE, 0xEF, 0xFE, IP_END_BYTE}; //last octet like last ip byte
#ifdef DATA_PIN
CRGB leds[NUM_LEDS];
#endif

IPAddress router_IP(192,168,55,1);
IPAddress sensor_IP(192,168,55,IP_END_BYTE);
IPAddress mqtt_IP(192,168,55,1);
IPAddress gateway = router_IP;
IPAddress subnet(255,255,255,0);
StaticJsonDocument<MAXIMUM_JSON_LEN> json_message;
EthernetClient ethClient;
EthernetUDP Udp;
PubSubClient mqtt(ethClient);
Button2 buttonA = Button2(PIN_BUTTON);
// Детектор движения
#ifdef PIN_IR
Button2 buttonB = Button2(PIN_IR);
#endif
Light light_main = Light();
Light light_slave = Light();
volatile int light_increment = 0; 
volatile int lastEncoded = 0;
volatile int startButton = 0;
#ifdef DATA_PIN
volatile int lastBackLightBrightness = 3;
volatile int color1 = 255;
volatile int color2 = 255;
volatile int color3 = 255;
#endif
unsigned long pooling = 0;
unsigned long lastReconnectAttempt = 0;


void serviceEncoderInterrupt() {
  int signalA = !digitalRead(PIN_SIGNAL_A);
  int signalB = !digitalRead(PIN_SIGNAL_B);

  int encoded = (signalB << 1) | signalA;  // converting the 2 pin value to single number
  int sum  = (lastEncoded << 2) | encoded; // adding it to the previous encoded value
if (DIRECTION) {
  if(sum == 0b0001 || sum == 0b0111 || sum == 0b1110 || sum == 0b1000) light_increment ++;
  if(sum == 0b0010 || sum == 0b1011 || sum == 0b1101 || sum == 0b0100) light_increment --;
}
else {
  if(sum == 0b0001 || sum == 0b0111 || sum == 0b1110 || sum == 0b1000) light_increment --;
  if(sum == 0b0010 || sum == 0b1011 || sum == 0b1101 || sum == 0b0100) light_increment ++;
}
  lastEncoded = encoded; // store this value for next time
}

#ifdef DATA_PIN
void set_color(int c1, int c2, int c3, int b){
for (byte j=0; j<NUM_LEDS; j++) {
leds[j] = CRGB(round((long)c1*b/255),round((long)c2*b/255),round((long)c3*b/255));
}
FastLED.show();
}
#endif



// Обработка нажатия кнопки
void pressed(Button2& btn) {
    if (btn == buttonA) {
    pooling = millis();
    }
}

void long_press() {
  if (light_slave.topicSet.length() > 0) {
  char json_buf[128];
  light_slave.Switch();
  if (light_slave.state){
  json_message["state"] = "ON";
  }
  else {
  json_message["state"] = "OFF";
  }
  serializeJson(json_message, json_buf, sizeof(json_buf));
  mqtt.publish(light_slave.topicSet.c_str(), json_buf);
  }
  else{
  #ifdef LOG_TOPIC
  mqtt.publish(LOG_TOPIC, "Cветильник 2 не настроен");
  #endif
  }
  json_message.clear();
}

void released(Button2& btn) {
    if ((btn == buttonA) && (pooling > 0) && (btn.wasPressedFor() < LONGCLICK)) {
    pooling = 0;
    if (light_main.topicSet.length() > 0){
        char json_buf[128];
        light_main.Switch();
        if (light_main.state){
          json_message["state"] = "ON";
        }
        else {
          json_message["state"] = "OFF";
        }
        serializeJson(json_message, json_buf, sizeof(json_buf));
        mqtt.publish(light_main.topicSet.c_str(), json_buf);
        json_message.clear();
      }
    }
    else if ((btn == buttonA) && (pooling > 0) && (btn.wasPressedFor() >= LONGCLICK)) {
    pooling = 0;
    long_press();
  }
}

void soft_Reset(){
asm volatile ("jmp 0x0000");
}

void mqtt_setup_connect(){
  mqtt.connect(MQTT_NAME);
  if (mqtt.connected()) {
  mqtt.subscribe(SETUP_TOPIC0);
  mqtt.subscribe(SETUP_TOPIC1);
  mqtt.subscribe(SETUP_TOPIC2);
  #ifdef DATA_PIN
  //'homeassistant/light/237/config' -m '{"~": "englishmile/light/237", "object_id": "backlight_237", "name": "backlight_237", "brightness_scale": 255, "cmd_t": "~/set", "schema": "json", "brightness": true, "color_mode": true, "enabled_by_default": true, "retain": true, "supported_color_modes": ["rgb"]}'
  {
  DynamicJsonDocument config_json(200);
  String config_str;
  config_json["~"] = "englishmile/light/" STR(ID);
 // config_json["object_id"] = "bl_" STR(ID);
  config_json["name"] = "backlight_" STR(ID);
 // config_json["brightness_scale"] = 255;
  config_json["cmd_t"] = "~/set";
  config_json["schema"] = "json";
  config_json["brightness"] = true;
  config_json["color_mode"] = true;
  JsonArray arr = config_json.createNestedArray("supported_color_modes");
  arr.add("rgb");
  config_json["retain"] = true;
  serializeJson(config_json, config_str);
  mqtt.publish("homeassistant/light/" STR(ID) "/config", config_str.c_str(), true);
  }
  #endif
  }
}


void update_state(Light &light, const char* state, long brightness){
if (state != nullptr && strcmp(state, "ON") == 0) {
light.state = 1;
if (brightness > 0) {
light.brightness = brightness;
}
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC,"Включен");
#endif
}
else if (state != nullptr && strcmp(state, "OFF") == 0) {
light.state = 0;
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC,"Выключен");
#endif
}
else {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "Неизвестное состояние светильника");
#endif
}
}

void on_message(char* topic, byte* payload, unsigned int length) {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, topic);
#endif
if (length == 0) {
  return;
}
char json_stack[MAXIMUM_JSON_LEN + 1];
char* json_text = json_stack;
char* json_allocated = nullptr;
if (length > MAXIMUM_JSON_LEN) {
  json_allocated = new char[length + 1];
  if (json_allocated == nullptr) {
#ifdef LOG_TOPIC
    mqtt.publish(LOG_TOPIC, "JSON allocation failed");
#endif
    return;
  }
  json_text = json_allocated;
}
memcpy(json_text, payload, length);
json_text[length] = '\0';

JsonDocument* json_doc = &json_message;
DynamicJsonDocument* dyn_json = nullptr;
DeserializationError err = deserializeJson(*json_doc, json_text);
if (err == DeserializationError::NoMemory) {
  size_t capacity = length * 2 + 256;
  dyn_json = new DynamicJsonDocument(capacity);
  if (dyn_json == nullptr) {
#ifdef LOG_TOPIC
    mqtt.publish(LOG_TOPIC, "JSON allocation failed");
#endif
    if (json_allocated) delete[] json_allocated;
    return;
  }
  json_message.clear();
  json_doc = dyn_json;
  err = deserializeJson(*json_doc, json_text);
}
if (err) {
#ifdef LOG_TOPIC
  mqtt.publish(LOG_TOPIC, "Serelization Error");
#endif
  if (dyn_json) delete dyn_json;
  if (json_allocated) delete[] json_allocated;
  return;
}

JsonDocument& doc = *json_doc;
//Начало блока разбора по темам

if (strcmp(topic, SETUP_TOPIC0) == 0) { // Обработка топика SETUP0
auto u_id = doc["light_id"].as<unsigned long>();
auto set = doc["set_topic"].as<const char*>();
auto state = doc["state_topic"].as<const char*>();
auto port = doc["port"].as<unsigned int>();
if (state != nullptr && set != nullptr) {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "id main ОК");
#endif
light_main.Setup(u_id, state, set, port);
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "change state light1:");
mqtt.publish(LOG_TOPIC, light_main.topicSet.c_str());
#endif
mqtt.subscribe(state);
}
else {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "Invalid setup for main light");
#endif
}
}

if (strcmp(topic, SETUP_TOPIC1) == 0) { // Обработка топика SETUP1
auto u_id = doc["light_id"].as<unsigned long>();
auto set = doc["set_topic"].as<const char*>();
auto state = doc["state_topic"].as<const char*>();
auto port = doc["port"].as<unsigned int>();
if (state != nullptr && set != nullptr) {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "id slave ОК");
#endif
light_slave.Setup(u_id, state, set, port);
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "change state light2:");
mqtt.publish(LOG_TOPIC, light_slave.topicSet.c_str());
#endif
mqtt.subscribe(state);
}
else {
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC, "Invalid setup for slave light");
#endif
}
}
#ifdef DATA_PIN
if (strcmp(topic, SETUP_TOPIC2) == 0) {
auto state = doc["state"].as<const char*>();
if (state != nullptr && strcmp(state, "ON") == 0) {
if (!doc["color"]["g"].isNull()){
color1 = doc["color"]["g"].as<int>();}
if (!doc["color"]["r"].isNull()){
color2 = doc["color"]["r"].as<int>();}
if (!doc["color"]["b"].isNull()){
color3 = doc["color"]["b"].as<int>();}
if (!doc["brightness"].isNull()){
lastBackLightBrightness = doc["brightness"].as<int>();
}
set_color(color1, color2, color3, lastBackLightBrightness);
}
else if (state != nullptr && strcmp(state, "OFF") == 0)
{
set_color(color1, color2, color3, 0);
}
}
#endif
if (light_main.topicState.length() > 0 && strcmp(topic, light_main.topicState.c_str()) == 0) { //обработка сообщения состояния для первого светильника
auto brightness = doc["brightness"].as<long>();
auto state = doc["state"].as<const char*>();
#ifdef LOG_TOPIC
mqtt.publish(LOG_TOPIC,"Получено состояние светильника 1");
#endif
update_state(light_main, state, brightness);
}
if (light_slave.topicState.length() > 0 && strcmp(topic, light_slave.topicState.c_str()) == 0) { //обработка сообщения состояния для второго светильника
  auto brightness = doc["brightness"].as<long>();
  auto state = doc["state"].as<const char*>();
#ifdef LOG_TOPIC
  mqtt.publish(LOG_TOPIC,"Получено состояние светильника 2");
#endif
  update_state(light_slave, state, brightness);
}

doc.clear();
if (dyn_json) delete dyn_json;
if (json_allocated) delete[] json_allocated;
}

#ifdef PIN_IR
void motion_on(Button2& btn) {
mqtt.publish("wc/motion", "1"); 
}

void motion_off(Button2& btn) {
mqtt.publish("wc/motion", "0");
}
#endif

void setup() {
  #ifdef DATA_PIN
  //initialize the backlight diods
  FastLED.addLeds<WS2812B, DATA_PIN, RGB>(leds, NUM_LEDS);
  #endif
  #ifdef SERIAL_DEBUG
  Serial.begin (SERIAL_DEBUG);
  #endif
  // setup encoder pins
  pinMode(PIN_SIGNAL_A, INPUT); 
  pinMode(PIN_SIGNAL_B, INPUT);
  pinMode(PIN_BUTTON, INPUT);
  #ifdef PIN_IR
  pinMode(PIN_IR, INPUT);
  #endif

  pinMode(ETH_RESET_PIN, OUTPUT);
  digitalWrite(ETH_RESET_PIN, LOW);
  //setup button
  #ifdef COMMON_GROUND
  digitalWrite(PIN_BUTTON, HIGH);
  #endif
  //buttonA.setPressedHandler(pressed);
  //buttonA.setReleasedHandler(released);
  buttonA.setDebounceTime(DEBOUNCE);
  buttonA.setPressedHandler(pressed);
  buttonA.setReleasedHandler(released);
  
  #ifdef PIN_IR
  buttonB.setDebounceTime(DEBOUNCE);
  buttonB.setPressedHandler(motion_on);
  buttonB.setReleasedHandler(motion_off);
  #endif

  // setup rotary encoder
  #ifdef COMMON_GROUND
  // enable pullup resistors on interrupt pins
  digitalWrite(PIN_SIGNAL_A, HIGH);
  digitalWrite(PIN_SIGNAL_B, HIGH);
  #endif
  attachInterrupt(0, serviceEncoderInterrupt, CHANGE); 
  attachInterrupt(1, serviceEncoderInterrupt, CHANGE);
  // wait little bit for init all and start ethernet
  delay(50);
  digitalWrite(ETH_RESET_PIN, HIGH);
  delay(50);
  Ethernet.begin(mac, sensor_IP, gateway, subnet);
  delay(500);
  mqtt.setServer(mqtt_IP, 1883);
  mqtt.setCallback(on_message);
  mqtt_setup_connect();
  Udp.begin(BACKLIGHT_PORT);
  #ifdef DATA_PIN
  set_color(color1,color2,color3,lastBackLightBrightness);
  #endif
  delay(200);
 }


void send_UDP_data(int increment){
byte packetBuffer[UDP_PACKET_SIZE]; //buffer to hold incoming and outgoing packets
memset(packetBuffer, 0, UDP_PACKET_SIZE);
if (light_main.state){
packetBuffer[0] = IP_END_BYTE;
packetBuffer[1] = light_main.unic_id & 0xff;
packetBuffer[2] = light_main.unic_id  >> 8;
packetBuffer[3] = light_main.unic_id  >> 16;
packetBuffer[4] = light_main.unic_id  >> 24;
packetBuffer[5] = increment & 0xff;
packetBuffer[6] = (uint16_t)increment >> 8;
Udp.beginPacket(router_IP, light_main.port);
Udp.write(packetBuffer, UDP_PACKET_SIZE);
Udp.endPacket();
#ifdef SERIAL_DEBUG
Serial.println("Main light Change");
Serial.print("Increment: ");
Serial.println(increment);
Serial.print("First byte: ");
Serial.println(increment & 0xff);
Serial.print("Second byte: ");
Serial.println((uint16_t)increment >> 8);
#endif
}
else if (light_slave.state){
packetBuffer[0] = IP_END_BYTE;
packetBuffer[1] = light_slave.unic_id & 0xff;
packetBuffer[2] = light_slave.unic_id  >> 8;
packetBuffer[3] = light_slave.unic_id  >> 16;
packetBuffer[4] = light_slave.unic_id  >> 24;
packetBuffer[5] = increment & 0xff;
packetBuffer[6] = (uint16_t)increment >> 8;
Udp.beginPacket(router_IP, light_slave.port);
Udp.write(packetBuffer, UDP_PACKET_SIZE);
Udp.endPacket();
#ifdef SERIAL_DEBUG
Serial.println("Slave light change");
Serial.print("Increment: ");
Serial.println(increment);
Serial.print("First byte: ");
Serial.println(increment & 0xff);
Serial.print("Second byte: ");
Serial.println((uint16_t)increment >> 8);
#endif
}
else{
#ifdef SERIAL_DEBUG
Serial.println("Change backlight: ");
#endif
#ifdef DATA_PIN
#ifdef ROTARY_BACKLIGHT  
if (((lastBackLightBrightness + increment) > 0) && ((lastBackLightBrightness + increment) <= 255)){
lastBackLightBrightness = lastBackLightBrightness + increment;  
}
else if ((lastBackLightBrightness + increment) <=0){
lastBackLightBrightness = 0;
}
else if ((lastBackLightBrightness + increment) > 255){
lastBackLightBrightness = 255;
}
set_color(color1,color2,color3,lastBackLightBrightness);
#endif
#endif
}
}

void loop() {
// Подключаемся к MQTT если не подключены
if (!mqtt.connected()){
  unsigned long now = millis();
  if (now - lastReconnectAttempt > RECONNECT_INTERVAL) {
    lastReconnectAttempt = now;
    mqtt_setup_connect();
  }
}

//rotary encoder signal need to bee push by network (UDP), mqtt is totaly slow....
int increment = 0;
ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    increment = light_increment;
    light_increment = 0;
}
if (increment > BIT_INCREMENT || increment < -BIT_INCREMENT) {
    send_UDP_data(increment);
}

buttonA.loop();
#ifdef PIN_IR
buttonB.loop();
#endif
// Зажжем второй светильник, если кнопка зажата долго
if ((pooling > 0) && ((millis()-pooling) > LONGCLICK)) {
  pooling = 0;
  long_press();
}
mqtt.loop();
}