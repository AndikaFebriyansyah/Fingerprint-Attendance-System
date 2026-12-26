#include <WiFi.h>
#include <WebServer.h>
#include <SD.h>
#include <SPI.h>

const char* SSID     = "YOUR_WIFI_SSID";
const char* PASSWORD = "YOUR_WIFI_PASSWORD";
#define SD_CS 5  // Match your SD module's CS pin

WebServer server(80);

// Lists the files in the SD card root as download links
void listFiles() {
  File root = SD.open("/");
  String html = "<h2>microSD contents:</h2><ul>";
  while (true) {
    File entry = root.openNextFile();
    if (!entry) break;
    html += "<li><a href=\"/file?name=";
    html += entry.name();
    html += "\">";
    html += entry.name();
    html += "</a></li>";
    entry.close();
  }
  root.close();
  html += "</ul>";
  server.send(200, "text/html", html);
}

void sendFile() {
  if (!server.hasArg("name")) {
    server.send(400, "text/plain", "Missing 'name' parameter");
    return;
  }

  File file = SD.open("/" + server.arg("name"));
  if (!file) {
    server.send(404, "text/plain", "File not found");
    return;
  }

  server.streamFile(file, "text/plain");
  file.close();
}

void setup() {
  Serial.begin(115200);

  Serial.print("Connecting to Wi-Fi");
  WiFi.begin(SSID, PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nConnected! ESP32 IP: " + WiFi.localIP().toString());

  if (!SD.begin(SD_CS)) {
    Serial.println("microSD initialization failed!");
    return;
  }

  server.on("/", listFiles);
  server.on("/file", sendFile);
  server.begin();
  Serial.println("Web server is running.");
}

void loop() {
  server.handleClient();
}