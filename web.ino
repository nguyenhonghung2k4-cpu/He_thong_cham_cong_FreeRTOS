#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

const char* ssid = "Manh Hien";
const char* password = "manhhien";
const char* mqtt_server = "thingsboard.cloud";
const int mqtt_port = 1883;
const char* token = "8WAcyrG3WNg7dR1PuO0K";

#define RX_PIN 16
#define TX_PIN 17

WiFiClient espClient;
PubSubClient client(espClient);

// Cấu trúc lưu trữ trạng thái để so sánh
struct UserRecord {
  String lastCheckInDate = "";
  String lastCheckOutTime = "";
};
UserRecord attendanceState[200]; // Quản lý cho tối đa 200 ID

void setup_wifi() {
  delay(10);
  Serial.print("Connecting to WiFi...");
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi Connected!");
}

void reconnect() {
  while (!client.connected()) {
    if (client.connect("ESP32_Attendance", token, NULL)) {
      Serial.println("ThingsBoard Connected!");
    } else {
      delay(5000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(9600, SERIAL_8N1, RX_PIN, TX_PIN); 
  setup_wifi();
  client.setServer(mqtt_server, mqtt_port);
}

void loop() {
  if (!client.connected()) reconnect();
  client.loop();

  if (Serial2.available()) {
    String data = Serial2.readStringUntil('\n'); 
    data.trim(); 
    
    int p1 = data.indexOf('|');
    int p2 = data.indexOf('|', p1+1);
    int p3 = data.indexOf('|', p2+1);
    int p4 = data.indexOf('|', p3+1);

    if (p1 > 0 && p2 > 0 && p3 > 0 && p4 > 0) {
      int id = data.substring(0, p1).toInt();
      String name = data.substring(p1+1, p2);
      String status = data.substring(p2+1, p3);
      String time = data.substring(p3+1, p4);
      String date = data.substring(p4+1);

      bool shouldSend = false;

      // --- LOGIC LỌC DỮ LIỆU ---
      if (status == "CHECK-IN OK") {
        // Chỉ gửi nếu chưa có bản ghi Check-in nào cho ngày hôm nay (Lấy giờ sớm nhất)
        if (attendanceState[id].lastCheckInDate != date) {
          attendanceState[id].lastCheckInDate = date;
          attendanceState[id].lastCheckOutTime = ""; // Reset giờ Out khi sang ngày mới
          shouldSend = true;
          Serial.println("Check-in moi: Gui gio som nhat");
        } else {
          Serial.println("Da ton tai Check-in, bo qua lan bam nay.");
        }
      } 
      else if (status == "CHECK-OUT OK") {
        // Luôn gửi Check-out (ThingsBoard sẽ tự cập nhật giá trị mới nhất làm giờ muộn nhất)
        // Hoặc có thể so sánh ở đây nếu bạn muốn giảm dung lượng gửi
        if (time > attendanceState[id].lastCheckOutTime) {
          attendanceState[id].lastCheckOutTime = time;
          shouldSend = true;
          Serial.println("Check-out moi: Cap nhat gio muon nhat");
        }
      }

      // --- GỬI DỮ LIỆU ---
      if (shouldSend) {
        StaticJsonDocument<256> jsonDoc;
        jsonDoc["id"] = id;
        jsonDoc["name"] = name;
        jsonDoc["status"] = status;
        jsonDoc["time"] = time;
        jsonDoc["date"] = date;

        char telemetryData[256];
        serializeJson(jsonDoc, telemetryData);
        client.publish("v1/devices/me/telemetry", telemetryData);
        Serial.println("Da day len ThingsBoard: " + String(telemetryData));
      }
    }
  }
}