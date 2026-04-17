#include <Wire.h>
#include "RTClib.h"

RTC_DS3231 rtc;

#define LED_PIN PC13 // Đèn LED tích hợp trên mạch STM32

void setup() {
  // Cấu hình đèn LED
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, HIGH); // Tắt đèn (LED PC13 là Active-LOW)

  // Khởi tạo I2C
  Wire.begin();
  Wire.setClock(100000);

  // Nháy đèn thật nhanh 5 lần để báo hiệu đang bắt đầu chạy
  for(int i=0; i<5; i++) {
    digitalWrite(LED_PIN, LOW); delay(50);
    digitalWrite(LED_PIN, HIGH); delay(50);
  }

  // Khởi tạo và kiểm tra RTC
  if (!rtc.begin()) {
    // LỖI: Không tìm thấy DS3231 -> Đèn LED sẽ SÁNG LIÊN TỤC KHÔNG TẮT
    digitalWrite(LED_PIN, LOW);
    while (1); // Treo máy ở đây
  }


  // Định dạng: (Năm, Tháng, Ngày, Giờ, Phút, Giây)
  rtc.adjust(DateTime(2026, 4, 16, 14, 47, 0));

  // Lệnh dưới đây (đang bị khóa) dùng để ép RTC chạy pin, 
  // chỉ mở ra nếu module bị lỗi không chịu chạy thời gian:
  // rtc.writeSqwPinMode(DS3231_OFF);
}

void loop() {
  digitalWrite(LED_PIN, LOW);
  delay(500);
  digitalWrite(LED_PIN, HIGH);
  delay(500);
}