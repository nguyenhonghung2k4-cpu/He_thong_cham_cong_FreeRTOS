#include <STM32FreeRTOS.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SH110X.h> 
#include <Adafruit_Fingerprint.h>
#include <Keypad.h>
#include <EEPROM.h>
#include "RTClib.h"          

// ====== CẤU HÌNH OLED & RTC ======
Adafruit_SH1106G display = Adafruit_SH1106G(128, 64, &Wire, -1);
RTC_DS3231 rtc;

// ====== CẤU HÌNH PHẦN CỨNG KHÁC ======
#define BUZZ_PIN PA8
const String ADMIN_PASSWORD = "1234"; //  có thể đổi thành số khác tùy ý
HardwareSerial Serial2(PA3, PA2);
Adafruit_Fingerprint finger = Adafruit_Fingerprint(&Serial2);
byte checkInCount[200];; // Lưu số lần bấm của từng ID (tối đa ID 199)
int lastDay = -1;       // Lưu ngày hiện tại để kiểm tra khi nào sang ngày mới
const byte ROWS = 4; const byte COLS = 3;
char keys[ROWS][COLS] = {
  {'1','2','3'}, {'4','5','6'}, {'7','8','9'}, {'*','0','#'}
};
byte rowPins[ROWS] = {PA4, PA5, PA6, PA7}; 
byte colPins[COLS] = {PB0, PB1, PB10};   
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

const char* const keyMap[10] = {" 0", ".-1", "ABC2", "DEF3", "GHI4", "JKL5", "MNO6", "PQRS7", "TUV8", "WXYZ9"};

// ====== CÁC MỐC GIỜ CHẤM CÔNG ======
const int SANG_VAO_H = 7; const int SANG_VAO_M = 30;
const int SANG_RA_H = 11; const int SANG_RA_M = 30;
const int CHIEU_VAO_H = 13; const int CHIEU_VAO_M = 30;
const int CHIEU_RA_H = 17; const int CHIEU_RA_M = 0;

// ====== FREERTOS MUTEX ======
SemaphoreHandle_t xI2CMutex;
volatile bool isOledBusy = false; // Trả về false vì Welcome đã xử lý xong trước khi chia luồng

void TaskUpdateDisplay(void *pvParameters);
void TaskSystemCore(void *pvParameters);

// ==========================================
// CÁC HÀM TIỆN ÍCH (Chỉ dùng khi FreeRTOS đã chạy)
// ==========================================
void buzzOn(int ms) { digitalWrite(BUZZ_PIN, HIGH); vTaskDelay(pdMS_TO_TICKS(ms)); digitalWrite(BUZZ_PIN, LOW); }
void buzzSuccess() { buzzOn(100); vTaskDelay(pdMS_TO_TICKS(50)); buzzOn(100); }
void buzzError() { buzzOn(300); vTaskDelay(pdMS_TO_TICKS(50)); buzzOn(150); }
void buzzShort() { buzzOn(80); }

void showSync(String l1, String l2="", String l3="", String l4="") {
  if (xSemaphoreTake(xI2CMutex, portMAX_DELAY) == pdTRUE) {
    display.clearDisplay(); display.setTextSize(1); display.setCursor(0,0); 
    display.println(l1); display.setCursor(0,16); display.println(l2); 
    display.setCursor(0,32); display.println(l3); display.println(l4); 
    display.display();
    xSemaphoreGive(xI2CMutex);
  }
}
bool checkAdminPassword() {
  String inputPass = "";
  isOledBusy = true; // Chặn Task UpdateDisplay cập nhật giờ đè lên màn hình nhập pass
  showSync("XAC NHAN ADMIN", "Nhap Pass:", "____", "#:OK  *:Xoa");
  
  while (true) {
    char k = keypad.getKey();
    if (k) {
      if (k >= '0' && k <= '9' && inputPass.length() < 6) {
        inputPass += k;
        buzzShort();
      } else if (k == '*') { 
        if (inputPass.length() > 0) inputPass.remove(inputPass.length() - 1);
        buzzShort();
      } else if (k == '#') {
        buzzShort();
        if (inputPass == ADMIN_PASSWORD) {
          showSync("DANG NHAP OK!");
          buzzSuccess();
          vTaskDelay(pdMS_TO_TICKS(1000));
          return true; // Cho phép đi tiếp
        } else {
          showSync("SAI MAT KHAU!", "Tu choi truy cap");
          buzzError();
          vTaskDelay(pdMS_TO_TICKS(2000));
          return false; // Thoát ra ngoài
        }
      }
      
      // Hiển thị mã hóa mật khẩu bằng dấu *
      String stars = "";
      for (int i = 0; i < inputPass.length(); i++) stars += "*";
      showSync("XAC NHAN ADMIN", "Nhap Pass:", stars, "#:OK  *:Xoa");
    }
    vTaskDelay(pdMS_TO_TICKS(20)); // Tránh treo Task
  }
}
// EEPROM
void setNameForID(int id, String name) {
  int addr = id * 16;
  for(int i = 0; i < name.length(); i++) {
    if(i < 15) EEPROM.write(addr + i, name[i]);
  }
  EEPROM.write(addr + name.length(), '\0');
}

String getNameForID(int id) {
  int addr = id * 16; String name = "";
  char c = EEPROM.read(addr);
  if(c == 0 || c == 255) return name; 
  for(int i = 0; i < 15; i++) {
    c = EEPROM.read(addr + i);
    if(c == '\0') break;
    name += c;
  }
  return name;
}
void clearNameForID(int id) { EEPROM.write(id * 16, '\0'); }

// ==========================================
// HÀM NHẬP LIỆU BẰNG BÀN PHÍM
// ==========================================
int getID_Keypad() {
  String kPadBuffer = "";
  showSync("NHAP ID:", "", "#:OK *:Xoa");
  while (true) { 
    char k = keypad.getKey();
    if (k) {
      if (k>='0' && k<='9' && kPadBuffer.length()<3) { kPadBuffer+=k; buzzShort(); }
      else if (k=='*' && kPadBuffer.length()>0) { kPadBuffer.remove(kPadBuffer.length()-1); buzzShort(); }
      else if (k=='#') { buzzShort(); if (kPadBuffer.length()>0) return kPadBuffer.toInt(); }
      showSync("NHAP ID:", kPadBuffer + "_", "#:OK *:Xoa");
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

String getName_Keypad() {
  String currentText = ""; int charIndex = 0; char lastKey = 0;
  unsigned long lastPressTime = 0; bool pending = false;    
  showSync("NHAP TEN:", "", "#:OK");
  while (true) { 
    unsigned long now = millis();
    if (pending && (now - lastPressTime > 1200)) {
      pending = false; lastKey = 0; charIndex = 0;
      showSync("NHAP TEN:", currentText, "#:OK");
    }
    char k = keypad.getKey();
    if (k) {
      buzzShort();
      if (k>='0' && k<='9') {
        int keyInt = k-'0'; String chars = keyMap[keyInt]; 
        if (k == lastKey && pending) {
          charIndex++; if (charIndex >= chars.length()) charIndex = 0;
          currentText[currentText.length()-1] = chars[charIndex]; lastPressTime = now; 
        } else {
          pending = true; lastKey = k; charIndex = 0; currentText += chars[0]; lastPressTime = now;
        }
      } else if (k=='*') { if (currentText.length()>0) { currentText.remove(currentText.length()-1); pending=false; lastKey=0; } }
      else if (k=='#') return currentText;
      
      String displayStr = currentText;
      if (pending) displayStr += "_";
      showSync("NHAP TEN:", displayStr, "#:OK");
    }
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

// ==========================================
// LUỒNG ĐĂNG KÝ VÀ XÓA VÂN TAY
// ==========================================
void enrollFlow(int id) {
  if (finger.loadModel(id) == FINGERPRINT_OK) { showSync("LOI: ID bi trung"); buzzError(); vTaskDelay(pdMS_TO_TICKS(2000)); return; }
  showSync("B1: Dat tay lan 1", "ID: " + String(id));
  int p = -1; unsigned long t = millis();
  while (p != FINGERPRINT_OK) { p = finger.getImage(); if (p == FINGERPRINT_NOFINGER && millis()-t > 15000) { showSync("Timeout"); buzzError(); vTaskDelay(pdMS_TO_TICKS(2000)); return; } vTaskDelay(pdMS_TO_TICKS(50)); }
  if (finger.image2Tz(1) != FINGERPRINT_OK) { buzzError(); vTaskDelay(pdMS_TO_TICKS(1000)); return; }
  if (finger.fingerFastSearch() == FINGERPRINT_OK) { showSync("LOI: Van tay da co"); buzzError(); vTaskDelay(pdMS_TO_TICKS(2000)); return; }
  
  showSync("Nhac tay ra..."); buzzSuccess(); vTaskDelay(pdMS_TO_TICKS(1500));
  
  showSync("B2: Dat tay lan 2", "ID: " + String(id));
  p = -1; t = millis();
  while (p != FINGERPRINT_OK) { p = finger.getImage(); if (p == FINGERPRINT_NOFINGER && millis()-t > 15000) { showSync("Timeout"); buzzError(); vTaskDelay(pdMS_TO_TICKS(2000)); return; } vTaskDelay(pdMS_TO_TICKS(50)); }
  if (finger.image2Tz(2) != FINGERPRINT_OK) return;
  if (finger.createModel() != FINGERPRINT_OK) return;
  if (finger.storeModel(id) == FINGERPRINT_OK) {
    buzzSuccess(); String name = getName_Keypad();
    if (name.length() > 0) setNameForID(id, name);
    showSync("DA LUU XONG", "ID: " + String(id), "Ten: " + name); vTaskDelay(pdMS_TO_TICKS(2000));
  } else { showSync("LOI: Luu that bai"); buzzError(); vTaskDelay(pdMS_TO_TICKS(2000)); }
}

void deleteFlow(int id) {
  if (finger.loadModel(id) != FINGERPRINT_OK) { showSync("LOI: ID rong"); buzzError(); } 
  else if (finger.deleteModel(id) == FINGERPRINT_OK) { clearNameForID(id); showSync("XOA THANH CONG"); buzzSuccess(); } 
  else { showSync("XOA THAT BAI"); buzzError(); }
  vTaskDelay(pdMS_TO_TICKS(2000));
}

// ==========================================
// SETUP HỆ THỐNG
// ==========================================
void setup() {
 Serial.begin(115200); 
  
  Serial1.begin(9600); 

  pinMode(BUZZ_PIN, OUTPUT);
  
  xI2CMutex = xSemaphoreCreateMutex();

  // Khởi tạo các module I2C
  Wire.begin();
  Wire.setClock(100000); 

  if (!rtc.begin()) {
    Serial.println("Lỗi: Không tìm thấy DS3231!"); while(1) delay(100);
  }
   //rtc.adjust(DateTime(2026, 3, 19, 10, 51, 0)); 

  if(!display.begin(0x3C, true)) {
    Serial.println("Lỗi OLED SH1106!"); while(1) delay(100);
  }

  // ----------------------------------------------------
  // GIAI ĐOẠN 1: MÀN HÌNH WELCOME & CHỜ BẤM PHÍM '0'
  // ----------------------------------------------------
  display.clearDisplay();
  display.setTextColor(SH110X_WHITE);
  display.setTextSize(1);
  display.setCursor(25, 10); 
  display.println("MAY CHAM CONG");

  display.setTextSize(2);
  display.setCursor(22, 25); 
  display.println("VAN TAY");

  display.setTextSize(1);
  display.setCursor(4, 55); 
  display.println("(Bam '0' de bat dau)");
  display.display();

  // Vòng lặp kẹt cứng ở đây cho đến khi bấm '0'
  while (keypad.getKey() != '0') {
    delay(50); // Dùng delay() vì FreeRTOS chưa chạy
  }

  // Kêu bíp báo hiệu đã bấm '0'
  digitalWrite(BUZZ_PIN, HIGH); delay(100); digitalWrite(BUZZ_PIN, LOW);


  // ----------------------------------------------------
  // GIAI ĐOẠN 2: KHỞI ĐỘNG HỆ ĐIỀU HÀNH & CẢM BIẾN
  // ----------------------------------------------------
  display.clearDisplay(); 
  display.setTextSize(1); display.setCursor(20, 20); 
  display.println("KHOI DONG OS..."); 
  display.display();
  delay(800); // Dừng một nhịp cho đẹp

  // Khởi tạo AS608
  Serial2.begin(57600); 
  finger.begin(57600);
  if (!finger.verifyPassword()) {
    display.clearDisplay(); display.setCursor(0,20); display.println("LOI AS608"); display.display();
    while (1) delay(100);
  }

  // Tạo và chạy các luồng OS
  xTaskCreate(TaskUpdateDisplay, "Display", 192, NULL, 1, NULL); 
  xTaskCreate(TaskSystemCore, "System", 256, NULL, 2, NULL);     

  vTaskStartScheduler();
}

void loop() {}

// ==========================================
// TASK 1: CẬP NHẬT ĐỒNG HỒ TỪ RTC
// ==========================================
void TaskUpdateDisplay(void *pvParameters) {
  (void) pvParameters;
  int last_s = -1;

  for (;;) {
    if (!isOledBusy) {
      DateTime now;
      if (xSemaphoreTake(xI2CMutex, portMAX_DELAY) == pdTRUE) {
        now = rtc.now();
        
        if (now.second() != last_s) {
          last_s = now.second();
          
          display.clearDisplay(); 
          display.setTextSize(1); display.setCursor(0,0);
          display.println("SAN SANG - Bam phim:");
          display.println("1:Them  2:Xoa");
          
          display.setCursor(15, 35);
          display.setTextSize(2);
          char tBuf[10];
          sprintf(tBuf, "%02d:%02d:%02d", now.hour(), now.minute(), now.second());
          display.print(tBuf);

          display.setTextSize(1); display.setCursor(30, 55);
          char dBuf[15];
          sprintf(dBuf, "%02d/%02d/%04d", now.day(), now.month(), 2026);
          display.print(dBuf);
        
          display.display();
        }
        xSemaphoreGive(xI2CMutex); 
      }
    }
    vTaskDelay(pdMS_TO_TICKS(200)); 
  }
}

// ==========================================
// TASK 2: XỬ LÝ LOGIC CHÍNH
// ==========================================

// ==========================================
void TaskSystemCore(void *pvParameters) {
  (void) pvParameters;

  for (;;) {
    // 1. LẤY THỜI GIAN & RESET NGÀY MỚI (CHỈ RESET MẢNG CHẤM CÔNG)
    DateTime now;
    if (xSemaphoreTake(xI2CMutex, portMAX_DELAY) == pdTRUE) {
      now = rtc.now();
      xSemaphoreGive(xI2CMutex);
    }

    if (now.day() != lastDay) {
      for (int i = 0; i < 200; i++) checkInCount[i] = 0; 
      lastDay = now.day();
      // Không đụng đến EEPROM nên Tên giữ nguyên
    }

    // 2. XỬ LÝ PHÍM BẤM (QUẢN LÝ - GIỮ NGUYÊN)
    char k = keypad.getKey();
    if (k) {
      if (k == '1') {
        if (checkAdminPassword()) {
          int id = getID_Keypad();
          if (id > 0 && id < 200) enrollFlow(id); 
        }
        isOledBusy = false;
      } else if (k == '2') {
        if (checkAdminPassword()) {
          int id = getID_Keypad();
          if (id > 0 && id < 200) deleteFlow(id);
        }
        isOledBusy = false;
      }
    }

    // 3. XỬ LÝ VÂN TAY (CHẤM CÔNG)
    if (!isOledBusy) {
      int p = finger.getImage();
      if (p == FINGERPRINT_OK) {
        isOledBusy = true; // Chặn màn hình đồng hồ để hiện kết quả
        if (finger.image2Tz() == FINGERPRINT_OK) {
          if (finger.fingerFastSearch() == FINGERPRINT_OK) {
            int id = finger.fingerID;
            String name = getNameForID(id);
            if (name.length() == 0) name = "User " + String(id);

            // LOGIC CHECK-IN/OUT THEO LƯỢT BẤM TRONG NGÀY
            String statusLine = "";
            if (checkInCount[id] == 0) {
              statusLine = "CHECK-IN OK";
              checkInCount[id] = 1; 
            } else {
              statusLine = "CHECK-OUT OK";
              checkInCount[id] = 2; 
            }

            // CHUẨN BỊ CHUỖI GỬI UART & HIỂN THỊ
            char dateBuf[12];
            sprintf(dateBuf, "%02d/%02d/%04d", now.day(), now.month(), 2026);
            char timeBuf[12];
            sprintf(timeBuf, "%02d:%02d:%02d", now.hour(), now.minute(), now.second());

            // GỬI UART SANG ESP32
            String sendData = String(id) + "|" + name + "|" + statusLine + "|" + String(timeBuf) + "|" + String(dateBuf) + "\n";
            Serial1.print(sendData);

            // HIỂN THỊ LÊN OLED (PHẦN NÀY ĐÃ ĐƯỢC KHÔI PHỤC ĐẦY ĐỦ)
            if (xSemaphoreTake(xI2CMutex, portMAX_DELAY) == pdTRUE) {
              display.clearDisplay();
              display.setTextSize(1);
              display.setCursor(0, 0);  display.print("ID: "); display.println(id);
              display.setCursor(0, 16); display.println(name);
              display.setCursor(0, 32); display.println(statusLine);
              display.setCursor(0, 48); display.print(timeBuf); 
              display.print(" "); display.print(dateBuf);
              display.display();
              xSemaphoreGive(xI2CMutex);
            }
            
            buzzSuccess(); // Kêu bíp báo thành công
            vTaskDelay(pdMS_TO_TICKS(3000)); // Hiện kết quả trong 3 giây
          } else {
            // Trường hợp vân tay lạ
            if (xSemaphoreTake(xI2CMutex, portMAX_DELAY) == pdTRUE) {
                display.clearDisplay();
                display.setCursor(0, 16); display.println("KHONG TIM THAY");
                display.setCursor(0, 32); display.println("Vui long dang ky");
                display.display();
                xSemaphoreGive(xI2CMutex);
            }
            buzzError();
            vTaskDelay(pdMS_TO_TICKS(1500));
          }
        }
        isOledBusy = false; // Trả lại màn hình cho đồng hồ
      }
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}